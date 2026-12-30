#!/usr/bin/env python3
"""Headless integration test for dynamic border styling and rule inspection."""
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

STARTUP_CONFIG = (
    '[[rules]]\napp_id = "style-box"\nfloating = true\ntags = 1\n'
    'border_color = "#1122AA"\nfocus_color = "#3344BB"\n'
    '[[rules]]\napp_id = "style-box"\noutput = "HEADLESS-1"\nborder_color = "#5566CC"\n'
    '[[rules]]\napp_id = "style-box"\ntitle = "hot-title"\n'
    'floating = false\ntags = 2\nfocus_color = "#FF00AA"\n'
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


def assert_inspect(ctl, cid, p_matches, p_winners, s_matches, s_winners, border, focus):
    data = ctl("inspect", cid)
    placement, style = data.get("placement"), data.get("style")
    assert data.get("id") == cid and isinstance(placement, dict) and isinstance(style, dict), data
    assert placement.get("matches") == p_matches and placement.get("winners") == p_winners, data
    assert style.get("matches") == s_matches and style.get("winners") == s_winners, data
    assert style.get("border_color") == border and style.get("focus_color") == focus, data


def exercise(server, sock_path, config_path, fifo_path, ctl_bin, ctl_env, children):
    ctl = lambda *args, **kw: run_ctl(ctl_bin, ctl_env, *args, **kw)
    wait_for(sock_path.is_socket, server, "control socket")
    assert (sock_path.stat().st_mode & 0o777) == 0o600
    wait_for(lambda: not ctl("outputs")["pending"] and len(ctl("outputs")["outputs"]) == 1,
             server, "initial output")
    out = ctl("outputs")["outputs"][0]
    assert out["enabled"] and out["name"] == "HEADLESS-1", out

    caps = ctl("capabilities")
    assert caps["version"] == 1 and "inspect" in caps["queries"], caps
    ctl("inspect", "999999", error="invalid_target")
    ctl("inspect", "0", error="invalid_request")

    def settled_clients():
        data = ctl("clients")
        return None if data["pending"] else data["clients"]

    def by_id(cid):
        cs = settled_clients()
        return None if cs is None else next((c for c in cs if c["id"] == cid), None)

    os.mkfifo(fifo_path)
    fifo_fd = os.open(fifo_path, os.O_RDWR | os.O_CLOEXEC)
    try:
        osc = 'while IFS= read -r t; do printf "\\033]2;%s\\007" "$t"; done < "$1"'
        foot = sp.Popen(
            ["foot", "-c", "/dev/null", "--app-id", "style-box", "--title", "initial-title",
             "sh", "-c", osc, "_", str(fifo_path)],
            env=ctl_env, stdin=sp.DEVNULL, stdout=sp.DEVNULL, stderr=sp.DEVNULL,
        )
        children.append(foot)
        wait_for(lambda: (cs := settled_clients()) is not None and len(cs) == 1,
                 server, "initial foot client", client=foot)
        client = settled_clients()[0]
        cid = client["id"]
        assert client["app_id"] == "style-box" and client["title"] == "initial-title", client
        assert client["floating"] is True and client["tags"] == 1, client

        frozen_m, frozen_w = [1], {"floating": 1, "tags": 1, "move_to": None}
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [1, 2], {"border_color": 2, "focus_color": 1}, "#5566cc", "#3344bb")

        saved = ctl("inspect", cid)
        assert saved["role"] == "toplevel" and saved["output"] == "HEADLESS-1", saved
        assert saved["placement"]["matched_fields"] == {"1": ["app_id"]}, saved
        assert saved["placement"]["generation"] == saved["style"]["generation"], saved

        # Live OSC title change activates rule 3 for styling only; placement stays frozen.
        os.write(fifo_fd, b"hot-title\n")
        wait_for(lambda: (c := by_id(cid)) is not None and c["title"] == "hot-title",
                 server, "OSC title hot-title", client=foot)
        live = by_id(cid)
        assert live["floating"] is True and live["tags"] == 1, live
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [1, 2, 3], {"border_color": 2, "focus_color": 3}, "#5566cc", "#ff00aa")

        hot = ctl("inspect", cid)
        assert hot["style"]["matched_fields"]["3"] == ["app_id", "title"], hot
        assert hot["placement"] == saved["placement"], hot

        # Removing the title match reverts focus_color to rule 1.
        os.write(fifo_fd, b"plain-title\n")
        wait_for(lambda: (c := by_id(cid)) is not None and c["title"] == "plain-title",
                 server, "OSC title plain-title", client=foot)
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [1, 2], {"border_color": 2, "focus_color": 1}, "#5566cc", "#3344bb")

        # Reload updates active style only; existing placement remains frozen.
        config_path.write_text(
            '[[rules]]\napp_id = "style-box"\nfloating = false\ntags = 4\nborder_color = "#00AA55"\n',
            encoding="utf-8",
        )
        assert ctl("reload")["changed"] is True
        updated = ctl("inspect", cid)
        assert updated["placement"] == saved["placement"], updated
        assert updated["style"]["generation"] == saved["style"]["generation"] + 1, updated
        config_path.write_text(config_path.read_text().replace("#00AA55", "#00aa55"))
        assert ctl("reload")["changed"] is False
        assert ctl("inspect", cid) == updated
        live = by_id(cid)
        assert live["floating"] is True and live["tags"] == 1, live
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [1], {"border_color": 1, "focus_color": None}, "#00aa55", None)

        # Invalid color values fail reload and preserve active style.
        for bad in ('border_color = "#12345"', 'focus_color = "#12345678"', 'border_color = "red"'):
            config_path.write_text(f'[[rules]]\napp_id = "style-box"\n{bad}\n', encoding="utf-8")
            ctl("reload", error="config")
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [1], {"border_color": 1, "focus_color": None}, "#00aa55", None)

        # Omission clears active style overrides while preserving map-time placement.
        config_path.write_text("", encoding="utf-8")
        assert ctl("reload")["changed"] is True
        live = by_id(cid)
        assert live["floating"] is True and live["tags"] == 1, live
        assert_inspect(ctl, cid, frozen_m, frozen_w,
                       [], {"border_color": None, "focus_color": None}, None, None)

        # Closing the client makes its ID stale.
        terminate_proc(foot)
        children.remove(foot)
        wait_for(lambda: (cs := settled_clients()) is not None and not cs, server, "foot close")
        ctl("inspect", cid, error="invalid_target")
    finally:
        os.close(fifo_fd)


def main():
    if len(sys.argv) != 3:
        sys.stderr.write(f"Usage: {sys.argv[0]} <dwl> <dwlctl>\n")
        sys.exit(2)
    dwl_bin, ctl_bin = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    with tempfile.TemporaryDirectory(prefix="dwl-style-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        config_path = root / "config/dwl/config.toml"
        config_path.parent.mkdir(parents=True, exist_ok=True)
        config_path.write_text(STARTUP_CONFIG, encoding="utf-8")
        stderr_path, sock_path = root / "dwl.stderr", root / "dwl-wayland-0.sock"
        server_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"), "HOME": work,
            "XDG_RUNTIME_DIR": work, "XDG_CONFIG_HOME": str(root / "config"),
            "WLR_BACKENDS": "headless", "WLR_RENDERER": "pixman", "WLR_HEADLESS_OUTPUTS": "1",
        }
        server_env.update({k: os.environ[k] for k in
                           ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH") if k in os.environ})
        ctl_env, children = dict(server_env, WAYLAND_DISPLAY="wayland-0"), []
        with open(stderr_path, "wb") as stderr_file:
            server = sp.Popen([dwl_bin], env=server_env, stdin=sp.DEVNULL,
                              stdout=sp.DEVNULL, stderr=stderr_file)
            failed = False
            try:
                exercise(server, sock_path, config_path, root / "title.fifo", ctl_bin, ctl_env, children)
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
        print("PASS dynamic border rules, live OSC title styling, inspect, reload rollback and stale ID")


if __name__ == "__main__":
    main()
