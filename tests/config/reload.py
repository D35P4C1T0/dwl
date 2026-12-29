#!/usr/bin/env python3
"""Headless integration test for runtime gap configuration loading and reload."""
import json
import os
from pathlib import Path
import select
import shlex
import subprocess as sp
import sys
import tempfile
import time


def parse_args():
    if len(sys.argv) != 3:
        sys.stderr.write(f"Usage: {sys.argv[0]} <dwl> <dwlctl>\n")
        sys.exit(2)
    return os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])


def wait_for(predicate, server, desc, timeout=5.0, client=None):
    deadline = time.monotonic() + timeout
    while not predicate():
        rc = server.poll()
        if rc is not None:
            raise RuntimeError(f"dwl exited early ({rc}) while waiting for {desc}")
        if client is not None:
            crc = client.poll()
            if crc is not None:
                raise RuntimeError(f"client exited early ({crc}) while waiting for {desc}")
        if time.monotonic() > deadline:
            raise TimeoutError(f"timeout waiting for {desc}")
        time.sleep(0.04)


def run_ctl(ctl_bin, ctl_env, *args, error=None):
    proc = sp.run(
        [ctl_bin, *args],
        env=ctl_env,
        stdin=sp.DEVNULL,
        stdout=sp.PIPE,
        stderr=sp.PIPE,
        text=True,
        timeout=4.0,
    )
    try:
        data = json.loads(proc.stdout)
    except json.JSONDecodeError as exc:
        raise AssertionError(
            f"dwlctl {args} produced non-JSON output "
            f"(rc={proc.returncode}, stdout={proc.stdout!r}, stderr={proc.stderr!r})"
        ) from exc

    if error is None:
        assert proc.returncode == 0 and data.get("ok") is True, (
            args, proc.returncode, data, proc.stderr,
        )
        assert "error" not in data, (args, data)
    else:
        assert proc.returncode != 0 and data.get("ok") is False, (
            args, proc.returncode, data, proc.stderr,
        )
        assert data.get("error") == error, (args, data)
    return data


def inset_box(box, gap):
    return {
        "x": box["x"] + gap,
        "y": box["y"] + gap,
        "width": box["width"] - 2 * gap,
        "height": box["height"] - 2 * gap,
    }


def stream_event(proc, name, timeout=4.0):
    ready, _, _ = select.select([proc.stdout], [], [], timeout)
    if not ready:
        raise TimeoutError(f"timeout waiting for subscription event {name!r}")
    line = proc.stdout.readline()
    if not line:
        err = ""
        try:
            proc.wait(timeout=1.0)
            err = proc.stderr.read().decode("utf-8", errors="replace").strip()
        except Exception:
            pass
        raise AssertionError(
            f"subscription closed while waiting for {name!r}"
            + (f" (stderr={err!r})" if err else "")
        )
    data = json.loads(line)
    assert data == {"ok": True, "event": name}, data


def drain_state_events(proc):
    while select.select([proc.stdout], [], [], 0)[0]:
        line = proc.stdout.readline()
        if not line:
            raise AssertionError("subscription closed unexpectedly")
        data = json.loads(line)
        assert data == {"ok": True, "event": "state"}, data


def assert_no_event(proc, duration=0.15):
    ready, _, _ = select.select([proc.stdout], [], [], duration)
    if ready:
        line = proc.stdout.readline()
        raise AssertionError(f"unexpected subscription output: {line!r}")
    assert proc.poll() is None, f"subscription exited unexpectedly ({proc.returncode})"


def exercise(server, sock_path, config_path, marker_path, ctl_bin, ctl_env, children):
    ctl = lambda *args, **kw: run_ctl(ctl_bin, ctl_env, *args, **kw)

    wait_for(sock_path.is_socket, server, "control socket")
    assert (sock_path.stat().st_mode & 0o777) == 0o600
    wait_for(
        lambda: marker_path.exists()
        and marker_path.read_text(encoding="utf-8").splitlines() == ["1"],
        server,
        "startup command marker",
    )

    wait_for(
        lambda: not ctl("outputs")["pending"] and len(ctl("outputs")["outputs"]) == 1,
        server,
        "initial settled output",
    )
    output = ctl("outputs")["outputs"][0]
    assert output["enabled"], output
    out_geom = output["geometry"]
    assert out_geom["width"] > 100 and out_geom["height"] > 100, out_geom

    foot = sp.Popen(
        [
            "foot", "-c", "/dev/null",
            "--app-id", "reload-tile",
            "--title", "reload-tile",
            "sleep", "60",
        ],
        env=ctl_env,
        stdin=sp.DEVNULL,
        stdout=sp.DEVNULL,
        stderr=sp.DEVNULL,
    )
    children.append(foot)

    def single_client():
        data = ctl("clients")
        if data["pending"] or len(data["clients"]) != 1:
            return None
        client = data["clients"][0]
        if client["geometry"]["width"] <= 0:
            return None
        return client

    def assert_geometry(expected):
        client = single_client()
        assert client is not None and client["geometry"] == expected, (
            f"geometry mismatch: got {client['geometry'] if client else None}, "
            f"expected {expected}"
        )

    wait_for(lambda: single_client() is not None, server, "initial Foot tile", client=foot)
    client = single_client()
    assert client["app_id"] == "reload-tile", client
    assert client["visible"] and not client["floating"] and not client["fullscreen"], client
    expected_start = inset_box(out_geom, 17)
    assert client["geometry"] == expected_start, (
        f"startup geometry mismatch: got {client['geometry']}, expected {expected_start}"
    )

    stream = sp.Popen(
        [ctl_bin, "subscribe"],
        env=ctl_env,
        stdin=sp.DEVNULL,
        stdout=sp.PIPE,
        stderr=sp.PIPE,
        bufsize=0,
    )
    children.append(stream)
    stream_event(stream, "ready")

    # Changed reload updates outer gap (and accepts inner gap) and notifies subscribers.
    config_path.write_text("[gaps]\ninner = 12\nouter = 29\nsmart = false\n", encoding="utf-8")
    res = ctl("reload")
    assert res.get("changed") is True, res
    stream_event(stream, "state")
    expected_reloaded = inset_box(out_geom, 29)
    wait_for(
        lambda: (c := single_client()) is not None and c["geometry"] == expected_reloaded,
        server,
        "settled geometry after changed reload",
        client=foot,
    )
    drain_state_events(stream)

    # Unchanged reload reports changed=false without altering geometry or notifying.
    res = ctl("reload")
    assert res.get("changed") is False, res
    assert_geometry(expected_reloaded)
    assert_no_event(stream)

    # Invalid TOML syntax, out-of-range values, and unknown keys fail and preserve geometry.
    for invalid_toml in (
        "[gaps\nouter = 5\n",
        "[gaps]\nouter = 257\nsmart = false\n",
        "[gaps]\nbogus = 1\n",
    ):
        config_path.write_text(invalid_toml, encoding="utf-8")
        ctl("reload", error="config")
        assert_geometry(expected_reloaded)
        assert_no_event(stream)

    # Missing config file on explicit reload fails and preserves active geometry.
    config_path.unlink()
    ctl("reload", error="config")
    assert_geometry(expected_reloaded)
    assert_no_event(stream)

    # Empty valid file recovers compiled defaults (smart=true removes outer gap for one tile).
    config_path.write_text("", encoding="utf-8")
    res = ctl("reload")
    assert res.get("changed") is True, res
    stream_event(stream, "state")
    expected_default = inset_box(out_geom, 0)
    wait_for(
        lambda: (c := single_client()) is not None and c["geometry"] == expected_default,
        server,
        "settled geometry after default recovery",
        client=foot,
    )
    drain_state_events(stream)

    # Repeating reload on the empty file is unchanged.
    res = ctl("reload")
    assert res.get("changed") is False, res
    assert_geometry(expected_default)
    assert_no_event(stream)

    # Reloads must never rerun the startup command.
    runs = marker_path.read_text(encoding="utf-8").splitlines()
    assert runs == ["1"], f"startup command ran {len(runs)} times: {runs!r}"


def terminate_proc(proc):
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=3.0)
        except sp.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=3.0)
    for pipe in (proc.stdout, proc.stderr):
        if pipe is not None:
            try:
                pipe.close()
            except OSError:
                pass


def main():
    dwl_bin, ctl_bin = parse_args()

    with tempfile.TemporaryDirectory(prefix="dwl-config-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        config_home = root / "config"
        config_path = config_home / "dwl" / "config.toml"
        config_path.parent.mkdir(parents=True, exist_ok=True)
        config_path.write_text("[gaps]\nsmart = false\nouter = 17\n", encoding="utf-8")

        marker_path = root / "startup.log"
        startup_cmd = f"printf '1\\n' >> {shlex.quote(str(marker_path))}; exec cat >/dev/null"
        stderr_path = root / "dwl.stderr"
        sock_path = root / "dwl-wayland-0.sock"

        server_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": work,
            "XDG_RUNTIME_DIR": work,
            "XDG_CONFIG_HOME": str(config_home),
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1",
        }
        for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH"):
            if key in os.environ:
                server_env[key] = os.environ[key]
        ctl_env = dict(server_env, WAYLAND_DISPLAY="wayland-0")

        children = []
        with open(stderr_path, "wb") as stderr_file:
            server = sp.Popen(
                [dwl_bin, "-s", startup_cmd],
                env=server_env,
                stdin=sp.DEVNULL,
                stdout=sp.DEVNULL,
                stderr=stderr_file,
            )
            failed = False
            try:
                exercise(
                    server,
                    sock_path,
                    config_path,
                    marker_path,
                    ctl_bin,
                    ctl_env,
                    children,
                )
            except BaseException:
                failed = True
                raise
            finally:
                for proc in reversed(children):
                    terminate_proc(proc)
                terminate_proc(server)
                if (failed or server.returncode != 0) and stderr_path.exists():
                    log = stderr_path.read_text("utf-8", errors="replace").strip()
                    if log:
                        sys.stderr.write(f"--- dwl stderr ---\n{log}\n")

        assert server.returncode == 0, f"dwl exited with {server.returncode}"
        assert not sock_path.exists(), f"stale control socket left at {sock_path}"
        print(
            "PASS config startup, changed/unchanged reload, "
            "invalid/missing rollback, default recovery and subscription"
        )


if __name__ == "__main__":
    main()
