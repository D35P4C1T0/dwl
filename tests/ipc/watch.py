#!/usr/bin/env python3
"""Headless integration test for live state subscription and view history actions."""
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

    caps = ctl("capabilities")
    assert caps["version"] == 1 and "batch" in caps["actions"], caps
    outputs = ctl("outputs")["outputs"]
    assert len(outputs) == 1, outputs
    output = outputs[0]
    output_id = output["id"]
    assert isinstance(output_id, str) and output_id.isdigit() and not output_id.startswith("0"), output
    assert output["enabled"] and output["selected"], output
    bad_output = str(int(output_id) + 1)

    def assert_tags(current, previous):
        data = ctl("tags")
        assert not data["pending"], data
        assert len(data["tags"]) == 1, data
        entry = data["tags"][0]
        assert (
            entry["output"] == output_id
            and entry["current"] == current
            and entry["previous"] == previous
        ), entry
        return entry

    tag_info = assert_tags(1, 1)
    tag_count = tag_info["count"]
    assert 2 <= tag_count <= 31, tag_info
    unknown_bit = str(1 << tag_count)
    mixed_unknown = str((1 << tag_count) | 1)

    with open_peer(sock_path) as sub:
        sub.send(b"v1 subscribe")
        ready = recv_json(sub, timeout=4.0)
        assert ready == READY_EVENT, ready

        # One-shot queries stay responsive while a subscriber is connected.
        assert ctl("outputs")["outputs"][0]["id"] == output_id
        assert_tags(1, 1)

        # Idle subscription must survive past the 1.5s one-shot peer deadline.
        assert_idle(sub, 1.8)
        assert ctl("capabilities")["version"] == 1
        assert_tags(1, 1)

        # Multi-step profile batch emits one settled state event.
        assert ctl(
            "batch", "gaps", output_id, "off", "layout", output_id, "centered"
        ) == {"ok": True, "changed": True}
        assert recv_json(sub, timeout=4.0) == STATE_EVENT
        assert_idle(sub, 0.1)
        entry = assert_tags(1, 1)
        assert entry["gaps_enabled"] is False and entry["layout"] == "|M|", entry

        # Net cancellation (including layout history) is unchanged and stays silent.
        assert ctl(
            "batch",
            "gaps", output_id, "toggle", "layout", output_id, "previous",
            "gaps", output_id, "toggle", "layout", output_id, "previous",
        ) == {"ok": True, "changed": False}
        assert_idle(sub, 0.1)

        # Late invalid target or malformed step aborts all changes without publishing.
        failed = ctl(
            "batch", "gaps", output_id, "on", "layout", output_id, "monocle",
            "gaps", bad_output, "off",
            expect_ok=False, expect_error="invalid_target",
        )
        assert type(failed.get("failed")) is int and failed["failed"] == 3, failed
        ctl(
            "batch", "gaps", output_id, "on", "layout", output_id, "bogus",
            expect_ok=False, expect_error="invalid_request",
        )
        assert_idle(sub, 0.1)
        entry = assert_tags(1, 1)
        assert entry["gaps_enabled"] is False and entry["layout"] == "|M|", entry

        # Restoring via layout previous verifies history was preserved across rejections.
        assert ctl(
            "batch", "gaps", output_id, "on", "layout", output_id, "previous"
        ) == {"ok": True, "changed": True}
        assert recv_json(sub, timeout=4.0) == STATE_EVENT
        assert_idle(sub, 0.1)
        entry = assert_tags(1, 1)
        assert entry["gaps_enabled"] is True and entry["layout"] == "[]=", entry

        # Only the previous layout changes. It must still be committed and observable.
        assert ctl("batch", "layout", output_id, "monocle", "layout", output_id, "tile")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["layout"] == "[]="
        assert ctl("layout", output_id, "previous")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["layout"] == "[M]"
        assert ctl("layout", output_id, "previous")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["layout"] == "[]="

        # Repeated values and invalid targets must not publish state.
        assert ctl("gaps", output_id, "off")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["gaps_enabled"] is False
        assert not ctl("gaps", output_id, "off")["changed"]
        ctl("layout", bad_output, "monocle", expect_ok=False, expect_error="invalid_target")
        assert_idle(sub, 0.1)
        assert ctl("layout", output_id, "monocle")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["layout"] == "[M]"
        assert not ctl("layout", output_id, "monocle")["changed"]
        assert_idle(sub, 0.1)

        # Select tag 2 on the active output, wait for invalidation, then requery settled tags.
        changed = ctl("view", output_id, "2")
        assert changed == {"ok": True, "changed": True}, changed
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event
        assert_tags(2, 1)

        assert assert_tags(2, 1)["gaps_enabled"] is True
        assert assert_tags(2, 1)["layout"] == "[]="

        # Re-selecting the active tag mask is a no-op with changed=false.
        noop = ctl("view", output_id, "2")
        assert noop == {"ok": True, "changed": False}, noop

        # Out-of-range masks, malformed masks, and unknown output IDs are rejected without mutating state.
        ctl("view", output_id, unknown_bit, expect_ok=False, expect_error="invalid_target")
        ctl("view", output_id, "0", expect_ok=False, expect_error="invalid_request")
        ctl("view", output_id, "02", expect_ok=False, expect_error="invalid_request")
        ctl("view", bad_output, "1", expect_ok=False, expect_error="invalid_target")
        assert_tags(2, 1)

        # No-ops and rejected actions must not notify subscribers.
        assert_idle(sub, 0.1)

        # Toggle tag 1 into a combined view (2 ^ 1 = 3), preserving previous history (1).
        toggled = ctl("toggleview", output_id, "1")
        assert toggled == {"ok": True, "changed": True}, toggled
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event
        assert_tags(3, 1)

        # Reject empty XOR, unknown bits, wrong output, and malformed requests with history intact.
        ctl("toggleview", output_id, "3", expect_ok=False, expect_error="invalid_target")
        ctl("toggleview", output_id, unknown_bit, expect_ok=False, expect_error="invalid_target")
        ctl("toggleview", output_id, mixed_unknown, expect_ok=False, expect_error="invalid_target")
        ctl("toggleview", output_id, "0", expect_ok=False, expect_error="invalid_request")
        ctl("toggleview", output_id, "01", expect_ok=False, expect_error="invalid_request")
        ctl("toggleview", bad_output, "1", expect_ok=False, expect_error="invalid_target")
        ctl("previous", bad_output, expect_ok=False, expect_error="invalid_target")
        ctl("previous", output_id, "1", expect_ok=False, expect_error="invalid_request")
        assert_tags(3, 1)
        assert_idle(sub, 0.1)

        # Calling previous twice swaps to the prior mask and restores the combined view.
        prev1 = ctl("previous", output_id)
        assert prev1 == {"ok": True, "changed": True}, prev1
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event
        assert_tags(1, 3)

        prev2 = ctl("previous", output_id)
        assert prev2 == {"ok": True, "changed": True}, prev2
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event
        assert_tags(3, 1)

        # Toggling tag 2 off returns to mask 1 with history at 1, making previous a no-op.
        untoggled = ctl("toggleview", output_id, "2")
        assert untoggled == {"ok": True, "changed": True}, untoggled
        event = recv_json(sub, timeout=4.0)
        assert event == STATE_EVENT, event
        assert_tags(1, 1)

        prev_noop = ctl("previous", output_id)
        assert prev_noop == {"ok": True, "changed": False}, prev_noop
        assert_tags(1, 1)
        assert_idle(sub, 0.1)

        assert assert_tags(1, 1)["gaps_enabled"] is False
        assert assert_tags(1, 1)["layout"] == "[M]"
        assert ctl("layout", output_id, "previous")["changed"]
        assert recv_json(sub) == STATE_EVENT
        assert assert_tags(1, 1)["layout"] == "[]="

        # Sending any client data after subscribe must close the subscription stream.
        sub.send(b"v1 tags")
        assert_closed(sub, timeout=2.0)

    # One-shot queries and actions stay responsive after subscriber disconnect.
    assert_tags(1, 1)
    assert ctl("view", output_id, "2") == {"ok": True, "changed": True}
    wait_for(
        lambda: (
            (t := ctl("tags")) and not t["pending"] and t["tags"][0]["current"] == 2
        ),
        server,
        "settled view to tag 2",
    )
    assert_tags(2, 1)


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
        print("PASS IPC watch subscription, idle survival, view/toggle/previous, rejections and stream close")


if __name__ == "__main__":
    main()
