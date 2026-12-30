#!/usr/bin/env python3
"""Headless integration test for per-device keyboard and pointer profiles."""
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

STARTUP_VALID = """\
[gaps]
outer = 17
smart = false

[[devices]]
name = "*"
layout = "us"
repeat_rate = 30
repeat_delay = 400
tap = true

[[devices]]
name = "Test-Keyboard-1"
repeat_rate = 40
natural_scroll = true
left_handed = false
"""

REORDERED_VALID = """\
[gaps]
outer = 17
smart = false

[[devices]]
name = "Test-Keyboard-1"
left_handed = false
natural_scroll = true
repeat_rate = 40

[[devices]]
name = "*"
tap = true
repeat_delay = 400
repeat_rate = 30
layout = "us"
"""

UPDATED_VALID = """\
[gaps]
outer = 23
smart = false

[[devices]]
name = "*"
layout = "us"
repeat_rate = 25
repeat_delay = 500

[[devices]]
name = "Trackpad-A"
tap = false
natural_scroll = true
left_handed = true

[[devices]]
name = "Keypad-B"
repeat_rate = 0
repeat_delay = 0
"""

STARTUP_BAD_LAYOUT = """\
[gaps]
outer = 33
smart = false

[[devices]]
name = "*"
layout = "dwlmissinglayout"
"""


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


def inset_box(box, gap):
    return {
        "x": box["x"] + gap,
        "y": box["y"] + gap,
        "width": box["width"] - 2 * gap,
        "height": box["height"] - 2 * gap,
    }


def assert_show(ctl, gaps, count):
    data = ctl("config", "show")
    assert data.get("watching") is False and data.get("gaps") == gaps, data
    assert type(data.get("device_profiles")) is int and data["device_profiles"] == count, data


def exercise_main(server, sock_path, config_path, ctl, ctl_env, children):
    wait_for(lambda: not ctl("outputs")["pending"] and len(ctl("outputs")["outputs"]) == 1,
             server, "initial output")
    out = ctl("outputs")["outputs"][0]
    assert out["enabled"], out
    out_geom = out["geometry"]

    assert_show(ctl, {"inner": 6, "outer": 17, "smart": False}, 2)

    foot = sp.Popen(["foot", "-c", "/dev/null", "--app-id", "dev-box", "--title", "dev-box",
                     "sleep", "60"], env=ctl_env, stdin=sp.DEVNULL, stdout=sp.DEVNULL, stderr=sp.DEVNULL)
    children.append(foot)

    def single_geom():
        data = ctl("clients")
        if data["pending"] or len(data["clients"]) != 1:
            return None
        geom = data["clients"][0]["geometry"]
        return geom if geom["width"] > 0 else None

    wait_for(lambda: single_geom() == inset_box(out_geom, 17), server, "startup inset 17", client=foot)

    # Reordering identical profiles is a no-op.
    config_path.write_text(REORDERED_VALID, encoding="utf-8")
    assert ctl("reload")["changed"] is False
    assert_show(ctl, {"inner": 6, "outer": 17, "smart": False}, 2)

    # Changed reload updates both device profiles and gaps.
    config_path.write_text(UPDATED_VALID, encoding="utf-8")
    assert ctl("reload")["changed"] is True
    assert ctl("reload")["changed"] is False
    assert_show(ctl, {"inner": 6, "outer": 23, "smart": False}, 3)
    wait_for(lambda: single_geom() == inset_box(out_geom, 23), server, "reloaded inset 23", client=foot)

    # Valid-syntax unknown XKB layout must fail at runtime even without keyboards and roll back gaps.
    config_path.write_text(
        '[gaps]\nouter = 41\nsmart = false\n[[devices]]\nname = "*"\nlayout = "dwlmissinglayout"\n',
        encoding="utf-8",
    )
    err = ctl("reload", error="config")
    assert err.get("path") == str(config_path) and err.get("line", 0) > 0, err
    assert "layout" in err.get("message", "").lower() or "dwlmissinglayout" in err.get("message", ""), err
    assert_show(ctl, {"inner": 6, "outer": 23, "smart": False}, 3)
    assert single_geom() == inset_box(out_geom, 23)

    # Invalid ranges, types, duplicates, layout syntax and empty profiles roll back gaps atomically.
    invalid_cases = (
        '[[devices]]\nname = "*"\nrepeat_rate = 101\n',
        '[[devices]]\nname = "*"\nrepeat_rate = -1\n',
        '[[devices]]\nname = "*"\nrepeat_delay = 5001\n',
        '[[devices]]\nname = "*"\nrepeat_delay = -1\n',
        '[[devices]]\nname = "*"\nlayout = "us,de"\n',
        '[[devices]]\nname = "*"\ntap = 1\n',
        '[[devices]]\nname = "Empty"\n',
        '[[devices]]\nname = "*"\ntap = true\n[[devices]]\nname = "*"\ntap = false\n',
    )
    for snippet in invalid_cases:
        config_path.write_text("[gaps]\nouter = 55\nsmart = false\n" + snippet, encoding="utf-8")
        ctl("reload", error="config")
        assert_show(ctl, {"inner": 6, "outer": 23, "smart": False}, 3)
        assert single_geom() == inset_box(out_geom, 23)

    # Device-only change reports changed=true while keeping gaps unchanged.
    config_path.write_text(
        '[gaps]\nouter = 23\nsmart = false\n[[devices]]\nname = "*"\ntap = true\n',
        encoding="utf-8",
    )
    assert ctl("reload")["changed"] is True
    assert_show(ctl, {"inner": 6, "outer": 23, "smart": False}, 1)

    # Omission clears device profiles and restores compiled gap defaults.
    config_path.write_text("", encoding="utf-8")
    assert ctl("reload")["changed"] is True
    assert ctl("reload")["changed"] is False
    assert_show(ctl, {"inner": 6, "outer": 8, "smart": True}, 0)
    wait_for(lambda: single_geom() == inset_box(out_geom, 0), server, "default inset 0", client=foot)


def exercise_bad_startup(server, sock_path, config_path, ctl, ctl_env, children):
    assert_show(ctl, {"inner": 6, "outer": 8, "smart": True}, 0)


def run_session(dwl_bin, ctl_bin, initial_toml, scenario):
    with tempfile.TemporaryDirectory(prefix="dwl-devices-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        config_path = root / "config/dwl/config.toml"
        config_path.parent.mkdir(parents=True, exist_ok=True)
        config_path.write_text(initial_toml, encoding="utf-8")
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
                ctl = lambda *args, **kw: run_ctl(ctl_bin, ctl_env, *args, **kw)
                wait_for(sock_path.is_socket, server, "control socket")
                assert (sock_path.stat().st_mode & 0o777) == 0o600
                scenario(server, sock_path, config_path, ctl, ctl_env, children)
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


def main():
    if len(sys.argv) != 3:
        sys.stderr.write(f"Usage: {sys.argv[0]} <dwl> <dwlctl>\n")
        sys.exit(2)
    dwl_bin, ctl_bin = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    run_session(dwl_bin, ctl_bin, STARTUP_VALID, exercise_main)
    run_session(dwl_bin, ctl_bin, STARTUP_BAD_LAYOUT, exercise_bad_startup)
    print("PASS device profiles startup, reorder no-op, layout validation, rollback and omission")


if __name__ == "__main__":
    main()
