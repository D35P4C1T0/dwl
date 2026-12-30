#!/usr/bin/env python3
"""Headless integration test for runtime window placement rules."""
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

STARTUP_CONFIG = (
    '[[rules]]\napp_id = "rule-box"\nrole = "toplevel"\noutput = "HEADLESS-1"\nfloating = true\ntags = 2\n'
    '[[rules]]\napp_id = "rule-box"\ntitle = "override"\nfloating = false\ntags = 4\n'
    '[[rules]]\napp_id = "rule-box"\nrole = "dialog"\ntags = 8\n'
    '[[rules]]\napp_id = "rule-box"\noutput = "HEADLESS-2"\ntags = 16\n'
    '[[rules]]\napp_id = "Gimp_EXAMPLE"\nfloating = false\n'
)


def wait_for(predicate, server, desc, timeout=5.0, client=None):
    deadline = time.monotonic() + timeout
    while not predicate():
        if (rc := server.poll()) is not None:
            raise RuntimeError(f"dwl exited early ({rc}) while waiting for {desc}")
        if client is not None and (crc := client.poll()) is not None:
            raise RuntimeError(f"client exited early ({crc}) while waiting for {desc}")
        if time.monotonic() > deadline:
            raise TimeoutError(f"timeout waiting for {desc}")
        time.sleep(0.04)


def run_ctl(ctl_bin, ctl_env, *args, error=None):
    proc = sp.run([ctl_bin, *args], env=ctl_env, stdin=sp.DEVNULL,
                  stdout=sp.PIPE, stderr=sp.PIPE, text=True, timeout=4.0)
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise AssertionError(
            f"dwlctl {args} non-JSON (rc={proc.returncode}, stdout={proc.stdout!r}, stderr={proc.stderr!r})"
        ) from exc
    if error is None:
        assert proc.returncode == 0 and data.get("ok") is True and "error" not in data, (args, data)
    else:
        assert proc.returncode != 0 and data.get("ok") is False and data.get("error") == error, (args, data)
    return data


def terminate_proc(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=3.0)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=3.0)


def exercise(server, sock_path, config_path, ctl_bin, ctl_env, children):
    ctl = lambda *args, **kw: run_ctl(ctl_bin, ctl_env, *args, **kw)
    wait_for(sock_path.is_socket, server, "control socket")
    assert (sock_path.stat().st_mode & 0o777) == 0o600
    count = int(ctl_env["WLR_HEADLESS_OUTPUTS"])
    wait_for(lambda: not ctl("outputs")["pending"] and len(ctl("outputs")["outputs"]) == count,
             server, "initial output")
    outputs = ctl("outputs")["outputs"]
    out = next(m for m in outputs if m["selected"])

    def settled_clients():
        data = ctl("clients")
        return None if data["pending"] else data["clients"]

    def find_client(pred):
        cs = settled_clients()
        return None if cs is None else next((c for c in cs if pred(c)), None)

    def spawn_check(app_id, title, floating, tags, keep=False):
        proc = sp.Popen(["foot", "-c", "/dev/null", "--app-id", app_id, "--title", title,
                         "sleep", "60"], env=ctl_env, stdin=sp.DEVNULL, stdout=sp.DEVNULL, stderr=sp.DEVNULL)
        children.append(proc)
        match = lambda c: c["app_id"] == app_id and c["title"] == title
        wait_for(lambda: find_client(match) is not None, server, f"{app_id}/{title}", client=proc)
        client = find_client(match)
        assert client["floating"] is floating and client["tags"] == tags, (app_id, title, client)
        if not keep:
            terminate_proc(proc)
            children.remove(proc)
            wait_for(lambda: (cs := settled_clients()) is not None
                     and all(c["id"] != client["id"] for c in cs), server, f"close {app_id}/{title}")
        return client

    if count == 2:
        dest = next(m for m in outputs if not m["selected"])
        config_path.write_text(
            f'[[rules]]\napp_id="placed"\nmove_to="{dest["name"]}"\n'
            f'[[rules]]\napp_id="placed"\noutput="{out["name"]}"\ntags=3\n'
            '[[rules]]\napp_id="fallback"\nmove_to="missing-output"\n'
            f'[[rules]]\napp_id="placed"\noutput="{dest["name"]}"\nfocus_color="#112233"\n',
            encoding="utf-8")
        assert ctl("reload")["changed"]
        fallback = spawn_check("fallback", "missing", False, 1, keep=True)
        assert fallback["output"] == out["id"]
        assert ctl("inspect", fallback["id"])["placement"]["missing_output"]
        placed = spawn_check("placed", "redirect", False, 3, keep=True)
        assert placed["output"] == dest["id"]
        trace = ctl("inspect", placed["id"])
        assert trace["placement"]["matches"] == [1, 2] and not trace["placement"]["missing_output"], trace
        assert trace["style"]["matches"] == [4] and trace["style"]["focus_color"] == "#112233", trace
        return

    # Startup matching on app_id, title, role, output, mismatch, ordered overrides and compiled rule.
    kept = spawn_check("my-rule-box", "plain", floating=True, tags=2, keep=True)
    spawn_check("my-rule-box", "has-override-title", floating=False, tags=4)
    spawn_check("other-app", "override", floating=False, tags=1)
    spawn_check("Gimp_EXAMPLE", "startup-gimp", floating=False, tags=1)

    # Rules-only reload affects future mappings only; existing clients keep original placement.
    config_path.write_text('[[rules]]\napp_id = "rule-box"\nfloating = false\ntags = 8\n', encoding="utf-8")
    assert ctl("reload")["changed"] is True
    assert ctl("reload")["changed"] is False
    live = find_client(lambda c: c["id"] == kept["id"])
    assert live is not None and live["floating"] is True and live["tags"] == 2, live
    spawn_check("my-rule-box", "after-reload", floating=False, tags=8)

    config_path.write_text("\n" + config_path.read_text(encoding="utf-8"), encoding="utf-8")
    assert not ctl("reload")["changed"]
    before = ctl("config", "show"), ctl("bindings")
    # Invalid reloads (schema error and tag bits beyond TAGCOUNT) preserve active rules.
    for invalid in ('[[rules]]\napp_id = "rule-box"\n', '[[rules]]\napp_id = "rule-box"\ntags = 512\n'):
        config_path.write_text('[gaps]\nouter=32\n[bindings]\n"Alt+j"="previous"\n' + invalid, encoding="utf-8")
        error = ctl("reload", error="config")
        if "512" in invalid:
            assert error["line"] == 7 and "tags" in error["message"], error
        assert before == (ctl("config", "show"), ctl("bindings"))
    spawn_check("my-rule-box", "after-invalid", floating=False, tags=8)

    # Omission restores compiled placement behavior without re-placing existing clients.
    config_path.write_text("", encoding="utf-8")
    assert ctl("reload")["changed"] is True
    live = find_client(lambda c: c["id"] == kept["id"])
    assert live is not None and live["floating"] is True and live["tags"] == 2, live
    spawn_check("my-rule-box", "after-omit", floating=False, tags=1)
    spawn_check("Gimp_EXAMPLE", "compiled-gimp", floating=True, tags=1)


def run_session(count):
    if len(sys.argv) != 3:
        sys.stderr.write(f"Usage: {sys.argv[0]} <dwl> <dwlctl>\n")
        sys.exit(2)
    dwl_bin, ctl_bin = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    with tempfile.TemporaryDirectory(prefix="dwl-rules-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        config_path = root / "config/dwl/config.toml"
        config_path.parent.mkdir(parents=True, exist_ok=True)
        config_path.write_text(STARTUP_CONFIG, encoding="utf-8")
        stderr_path, sock_path = root / "dwl.stderr", root / "dwl-wayland-0.sock"
        server_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": work,
            "XDG_RUNTIME_DIR": work, "XDG_CONFIG_HOME": str(root / "config"),
            "WLR_BACKENDS": "headless", "WLR_RENDERER": "pixman", "WLR_HEADLESS_OUTPUTS": str(count),
        }
        server_env.update({k: os.environ[k] for k in
                           ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH") if k in os.environ})
        ctl_env, children = dict(server_env, WAYLAND_DISPLAY="wayland-0"), []
        with open(stderr_path, "wb") as stderr_file:
            server = sp.Popen([dwl_bin], env=server_env, stdin=sp.DEVNULL,
                              stdout=sp.DEVNULL, stderr=stderr_file)
            failed = False
            try:
                exercise(server, sock_path, config_path, ctl_bin, ctl_env, children)
            except BaseException:
                failed = True
                raise
            finally:
                for proc in reversed([server, *children]):
                    terminate_proc(proc)
                if (failed or server.returncode != 0) and stderr_path.exists():
                    if log := stderr_path.read_text("utf-8", errors="replace").strip():
                        sys.stderr.write(f"--- dwl stderr ---\n{log}\n")
        assert server.returncode == 0 and not sock_path.exists()



if __name__ == "__main__":
    run_session(1)
    run_session(2)
    print("PASS runtime placement rules, overrides, reload, rollback, omission and output routing")
