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


def assert_config(ctl, watching, inner, outer, smart):
    data = ctl("config", "show")
    gaps = data.get("gaps")
    assert data.get("watching") is watching and isinstance(gaps, dict), data
    assert (
        type(gaps.get("inner")) is int
        and type(gaps.get("outer")) is int
        and gaps.get("smart") is smart
        and gaps == {"inner": inner, "outer": outer, "smart": smart}
    ), data


def atomic_write(path, text, preserve_mtime=False):
    st = path.stat() if preserve_mtime and path.exists() else None
    tmp = path.parent / f".{path.name}.tmp"
    tmp.write_text(text, encoding="utf-8")
    if st is not None:
        os.utime(tmp, ns=(st.st_atime_ns, st.st_mtime_ns))
    os.replace(tmp, path)


def exercise_watch(ctl, config_path, stream, assert_geometry, wait_settled):
    # A shortcut-only update still notifies subscribers.
    atomic_write(config_path, '[gaps]\nsmart=false\nouter=17\n[bindings]\n"Super+j"="swap-left"\n')
    wait_settled(17, "automatic binding update")
    assert any(k["action"] == "swap-left" for k in ctl("bindings")["bindings"])

    # In-place edit triggers automatic reload once stable for two samples.
    config_path.write_text("[gaps]\ninner = 10\nouter = 23\nsmart = false\n", encoding="utf-8")
    wait_settled(23, "automatic geometry after in-place edit")
    assert_config(ctl, True, 10, 23, False)
    assert not any(k["action"] == "swap-left" for k in ctl("bindings")["bindings"])

    # Repeated atomic replacements (including same-size with preserved mtime) reload automatically.
    atomic_write(config_path, "[gaps]\ninner = 11\nouter = 31\nsmart = false\n")
    wait_settled(31, "automatic geometry after first atomic replace")
    assert_config(ctl, True, 11, 31, False)

    atomic_write(
        config_path,
        "[gaps]\ninner = 14\nouter = 35\nsmart = false\n",
        preserve_mtime=True,
    )
    expected_active = wait_settled(35, "automatic geometry after second atomic replace")
    assert_config(ctl, True, 14, 35, False)

    # Invalid file preserves active geometry and settings without notifying.
    config_path.write_text("[gaps\nouter = 5\n", encoding="utf-8")
    assert_no_event(stream, 0.8)
    assert_geometry(expected_active)
    assert_config(ctl, True, 14, 35, False)

    # Missing file preserves active geometry and settings without notifying.
    config_path.unlink()
    assert_no_event(stream, 0.8)
    assert_geometry(expected_active)
    assert_config(ctl, True, 14, 35, False)

    # Recreating the file as empty recovers compiled defaults automatically.
    config_path.write_text("", encoding="utf-8")
    wait_settled(0, "automatic geometry after recreation and default recovery")
    assert_config(ctl, True, 6, 8, True)


def exercise(server, sock_path, config_path, marker_path, ctl_bin, ctl_env, children, watch=False):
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

    def wait_settled(gap, desc):
        expected = inset_box(out_geom, gap)
        stream_event(stream, "state")
        wait_for(
            lambda: (c := single_client()) is not None and c["geometry"] == expected,
            server,
            desc,
            client=foot,
        )
        drain_state_events(stream)
        return expected

    assert_config(ctl, watch, 6, 17, False)
    assert any(k["action"] == "focus-up" for k in ctl("bindings")["bindings"])
    if watch:
        exercise_watch(ctl, config_path, stream, assert_geometry, wait_settled)
        return

    # Manual mode must ignore a valid edit for >0.8s until an explicit reload.
    config_path.write_text("[gaps]\ninner = 12\nouter = 29\nsmart = false\n", encoding="utf-8")
    assert_no_event(stream, 0.8)
    assert_geometry(expected_start)
    assert_config(ctl, False, 6, 17, False)

    # Changed reload updates outer gap (and accepts inner gap) and notifies subscribers.
    res = ctl("reload")
    assert res.get("changed") is True, res
    expected_reloaded = wait_settled(29, "settled geometry after changed reload")
    assert_config(ctl, False, 12, 29, False)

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
        assert_config(ctl, False, 12, 29, False)
        assert_no_event(stream)

    # Missing config file on explicit reload fails and preserves active geometry.
    config_path.unlink()
    ctl("reload", error="config")
    assert_geometry(expected_reloaded)
    assert_config(ctl, False, 12, 29, False)
    assert_no_event(stream)

    # Empty valid file recovers compiled defaults (smart=true removes outer gap for one tile).
    config_path.write_text("", encoding="utf-8")
    res = ctl("reload")
    assert res.get("changed") is True, res
    expected_default = wait_settled(0, "settled geometry after default recovery")
    assert_config(ctl, False, 6, 8, True)

    # Repeating reload on the empty file is unchanged.
    res = ctl("reload")
    assert res.get("changed") is False, res
    assert_geometry(expected_default)
    assert_no_event(stream)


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


def run_session(dwl_bin, ctl_bin, watch=False):
    with tempfile.TemporaryDirectory(prefix="dwl-config-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        config_home = root / "config"
        config_path = config_home / "dwl" / "config.toml"
        config_path.parent.mkdir(parents=True, exist_ok=True)
        config_path.write_text('[gaps]\nsmart = false\nouter = 17\n[bindings]\n"Super+j"="focus-up"\n', encoding="utf-8")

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
        cmd = [dwl_bin, "-w", "-s", startup_cmd] if watch else [dwl_bin, "-s", startup_cmd]
        with open(stderr_path, "wb") as stderr_file:
            server = sp.Popen(
                cmd,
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
                    watch=watch,
                )
                runs = marker_path.read_text(encoding="utf-8").splitlines()
                assert runs == ["1"], f"startup command ran {len(runs)} times: {runs!r}"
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


def main():
    dwl_bin, ctl_bin = parse_args()
    run_session(dwl_bin, ctl_bin, watch=False)
    run_session(dwl_bin, ctl_bin, watch=True)
    print(
        "PASS config manual reload, watch auto-reload, atomic replace, "
        "rollback, recovery, config show and subscription"
    )


if __name__ == "__main__":
    main()
