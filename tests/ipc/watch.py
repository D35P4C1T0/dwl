#!/usr/bin/env python3
"""Headless integration test for M2b live state subscription and view selection."""
import json
import os
from pathlib import Path
import select
import socket
import subprocess as sp
import sys
import tempfile
import time

IPC_REPLY_MAX = 65536
READY_EVENT = {"ok": True, "event": "ready"}
STATE_EVENT = {"ok": True, "event": "state"}


def parse_args():
    if len(sys.argv) != 3:
        sys.stderr.write(f"Usage: {sys.argv[0]} <dwl> <dwlctl>\n")
        sys.exit(2)
    return os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])


def wait_for(predicate, server, desc, timeout=5.0):
    deadline = time.monotonic() + timeout
    while not predicate():
        rc = server.poll()
        if rc is not None:
            raise RuntimeError(f"dwl exited early ({rc}) while waiting for {desc}")
        if time.monotonic() > deadline:
            raise TimeoutError(f"timeout waiting for {desc}")
        time.sleep(0.04)


def open_peer(sock_path, timeout=4.0):
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    sock.settimeout(timeout)
    sock.connect(str(sock_path))
    return sock


def recv_packet(sock, timeout=4.0):
    deadline = time.monotonic() + timeout
    while True:
        rem = deadline - time.monotonic()
        if rem <= 0:
            raise TimeoutError(f"timed out after {timeout:.1f}s waiting for IPC packet")
        readable, _, _ = select.select([sock], [], [], rem)
        if not readable:
            continue
        payload, _, flags, _ = sock.recvmsg(IPC_REPLY_MAX)
        if flags & socket.MSG_TRUNC:
            raise AssertionError("received truncated IPC packet")
        return payload


def recv_json(sock, timeout=4.0):
    payload = recv_packet(sock, timeout=timeout)
    if not payload:
        raise AssertionError("unexpected EOF on IPC subscription stream")
    return json.loads(payload.decode("utf-8"))


def run_ctl(ctl_bin, ctl_env, *args, expect_ok=True, expect_error=None):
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
            f"dwlctl {args} produced non-JSON output (rc={proc.returncode}, "
            f"stdout={proc.stdout!r}, stderr={proc.stderr!r})"
        ) from exc

    if expect_ok:
        assert proc.returncode == 0 and data.get("ok") is True, (
            args, proc.returncode, data, proc.stderr,
        )
    else:
        assert proc.returncode != 0 and data.get("ok") is False, (
            args, proc.returncode, data, proc.stderr,
        )
        err = data.get("error")
        assert isinstance(err, str) and err, (args, data)
        if expect_error is not None:
            assert err == expect_error, (args, data)
        else:
            assert err not in ("locked", "reply_too_large"), (args, data)
    return data


def assert_idle(sock, duration):
    deadline = time.monotonic() + duration
    while True:
        rem = deadline - time.monotonic()
        if rem <= 0:
            return
        readable, _, _ = select.select([sock], [], [], rem)
        if not readable:
            continue
        try:
            payload = recv_packet(sock, timeout=0.5)
        except ConnectionResetError as exc:
            raise AssertionError(f"idle subscription reset before {duration:.1f}s") from exc
        if not payload:
            raise AssertionError(f"idle subscription closed before {duration:.1f}s")
        raise AssertionError(f"unexpected packet on idle subscription: {payload!r}")


def assert_closed(sock, timeout=2.0):
    deadline = time.monotonic() + timeout
    while True:
        rem = deadline - time.monotonic()
        if rem <= 0:
            raise AssertionError("subscription stream stayed open after extra client input")
        readable, _, _ = select.select([sock], [], [], rem)
        if not readable:
            continue
        try:
            payload = recv_packet(sock, timeout=0.5)
        except ConnectionResetError:
            return
        if payload == b"":
            return
        raise AssertionError(f"expected close after extra input, got {payload!r}")


def exercise(server, sock_path, ctl_bin, ctl_env):
    ctl = lambda *args, **kw: run_ctl(ctl_bin, ctl_env, *args, **kw)

    wait_for(sock_path.is_socket, server, "control socket")
    assert (sock_path.stat().st_mode & 0o777) == 0o600
    wait_for(
        lambda: not ctl("tags")["pending"] and len(ctl("outputs")["outputs"]) == 1,
        server,
        "initial settled output",
    )

    assert ctl("capabilities")["version"] == 1
    outputs = ctl("outputs")["outputs"]
    assert len(outputs) == 1, outputs
    output = outputs[0]
    output_id = output["id"]
    assert isinstance(output_id, str) and output_id.isdigit() and not output_id.startswith("0"), output
    assert output["enabled"] and output["selected"], output

    initial_tags = ctl("tags")
    assert not initial_tags["pending"], initial_tags
    assert len(initial_tags["tags"]) == 1, initial_tags
    tag_info = initial_tags["tags"][0]
    assert tag_info["output"] == output_id, tag_info
    tag_count = tag_info["count"]
    assert 2 <= tag_count <= 31 and tag_info["current"] == 1, tag_info

    with open_peer(sock_path) as sub:
        sub.send(b"v1 subscribe")
        ready = recv_json(sub, timeout=4.0)
        assert ready == READY_EVENT, ready

        # One-shot queries stay responsive while a subscriber is connected.
        assert ctl("outputs")["outputs"][0]["id"] == output_id
        assert ctl("tags")["tags"][0]["current"] == 1

        # Idle subscription must survive past the 1.5s one-shot peer deadline.
        assert_idle(sub, 1.8)
        assert ctl("capabilities")["version"] == 1
        assert ctl("tags")["tags"][0]["current"] == 1

        # Select tag 2 on the active output, wait for invalidation, then requery settled tags.
        changed = ctl("view", output_id, "2")
        assert changed == {"ok": True, "changed": True}, changed
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event

        after = ctl("tags")
        assert not after["pending"], after
        settled = after["tags"][0]
        assert settled["output"] == output_id and settled["current"] == 2 and settled["previous"] == 1, settled

        # Re-selecting the active tag mask is a no-op with changed=false.
        noop = ctl("view", output_id, "2")
        assert noop == {"ok": True, "changed": False}, noop

        # Out-of-range masks, malformed masks, and unknown output IDs are rejected without mutating state.
        ctl("view", output_id, str(1 << tag_count), expect_ok=False)
        ctl("view", output_id, "0", expect_ok=False, expect_error="invalid_request")
        ctl("view", output_id, "02", expect_ok=False, expect_error="invalid_request")
        ctl("view", str(int(output_id) + 1), "1", expect_ok=False)

        unchanged = ctl("tags")
        assert not unchanged["pending"], unchanged
        still = unchanged["tags"][0]
        assert still["current"] == 2 and still["previous"] == 1, still

        # Drain any coalesced extra state invalidations before testing extra client input.
        while select.select([sub], [], [], 0.0)[0]:
            extra = recv_packet(sub, timeout=0.5)
            assert extra, "subscription closed unexpectedly before extra input"
            assert json.loads(extra.decode("utf-8")) == STATE_EVENT, extra

        # Sending any client data after subscribe must close the subscription stream.
        sub.send(b"v1 tags")
        assert_closed(sub, timeout=2.0)

    # One-shot queries and actions stay responsive after subscriber disconnect.
    assert ctl("tags")["tags"][0]["current"] == 2
    assert ctl("view", output_id, "1") == {"ok": True, "changed": True}
    wait_for(
        lambda: (
            (t := ctl("tags")) and not t["pending"] and t["tags"][0]["current"] == 1
        ),
        server,
        "settled return to tag 1",
    )


def main():
    if not hasattr(socket, "SOCK_SEQPACKET"):
        raise RuntimeError("SOCK_SEQPACKET requires Linux")
    dwl_bin, ctl_bin = parse_args()

    with tempfile.TemporaryDirectory(prefix="dwl-watch-", dir="/tmp") as work:
        os.chmod(work, 0o700)
        root = Path(work)
        stderr_path = root / "dwl.stderr"
        sock_path = root / "dwl-wayland-0.sock"
        server_env = {
            "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
            "HOME": work,
            "XDG_RUNTIME_DIR": work,
            "WLR_BACKENDS": "headless",
            "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1",
        }
        for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH"):
            if key in os.environ:
                server_env[key] = os.environ[key]
        ctl_env = dict(server_env, WAYLAND_DISPLAY="wayland-0")

        with open(stderr_path, "wb") as stderr_file:
            server = sp.Popen(
                [dwl_bin],
                env=server_env,
                stdin=sp.DEVNULL,
                stdout=sp.DEVNULL,
                stderr=stderr_file,
            )
            failed = False
            try:
                exercise(server, sock_path, ctl_bin, ctl_env)
            except BaseException:
                failed = True
                raise
            finally:
                if server.poll() is None:
                    server.terminate()
                    try:
                        server.wait(timeout=3.0)
                    except sp.TimeoutExpired:
                        server.kill()
                        server.wait(timeout=3.0)
                if (failed or server.returncode != 0) and stderr_path.exists():
                    log = stderr_path.read_text("utf-8", errors="replace").strip()
                    if log:
                        sys.stderr.write(f"--- dwl stderr ---\n{log}\n")

        assert server.returncode == 0, f"dwl exited with {server.returncode}"
        assert not sock_path.exists(), f"stale control socket left at {sock_path}"
        print("PASS IPC watch subscription, idle survival, view selection, rejections and stream close")


if __name__ == "__main__":
    main()
