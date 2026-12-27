#!/usr/bin/env python3
"""Standalone tests for src/ipc/dwlctl.c against a private fake SEQPACKET server."""

import os
import shlex
import socket
import subprocess
import sys
import tempfile
import threading
import time

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DWLCTL_SRC = os.path.join(REPO_ROOT, "src", "ipc", "dwlctl.c")
IPC_REPLY_MAX = 65536


class FakeServer:
    """Single-shot or multi-request private AF_UNIX SOCK_SEQPACKET server."""

    def __init__(self, sock_path, handler):
        self.sock_path = sock_path
        self.handler = handler
        self.received = []
        self.errors = []
        self._stop = threading.Event()
        self.srv = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.srv.bind(sock_path)
        self.srv.listen(8)
        self.srv.settimeout(0.2)
        self.thread = threading.Thread(target=self._run, daemon=True)
        self.thread.start()

    def _run(self):
        while not self._stop.is_set():
            try:
                conn, _ = self.srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            with conn:
                try:
                    conn.settimeout(1.0)
                    data = conn.recv(4096)
                    self.received.append(data)
                    self.handler(conn, data)
                except Exception as exc:  # pragma: no cover
                    self.errors.append(str(exc))

    def close(self):
        self._stop.set()
        try:
            self.srv.close()
        except OSError:
            pass
        self.thread.join(timeout=2.0)
        if os.path.exists(self.sock_path):
            os.unlink(self.sock_path)


def compile_dwlctl(build_dir):
    out = os.path.join(build_dir, "dwlctl")
    cflags = shlex.split(os.environ.get("CFLAGS", ""))
    ldflags = shlex.split(os.environ.get("LDFLAGS", ""))
    cmd = [
        os.environ.get("CC", "cc"),
        "-O1",
        "-g",
        "-Wpedantic",
        "-Wall",
        "-Wextra",
        "-Wdeclaration-after-statement",
        "-Wno-unused-parameter",
        "-Wshadow",
        "-Wunused-macros",
        "-Werror=strict-prototypes",
        "-Werror=implicit",
        "-Werror=return-type",
        "-Werror=incompatible-pointer-types",
        "-Wfloat-conversion",
        "-Werror",
        *cflags,
        DWLCTL_SRC,
        *ldflags,
        "-o",
        out,
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"compile failed:\n{res.stderr}")
    return out


def run_ctl(binary, args, runtime_dir=None, display=None, timeout=5.0):
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin")}
    for k in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS"):
        if k in os.environ:
            env[k] = os.environ[k]
    if runtime_dir is not None:
        env["XDG_RUNTIME_DIR"] = runtime_dir
    if display is not None:
        env["WAYLAND_DISPLAY"] = display
    return subprocess.run(
        [binary, *args],
        env=env,
        capture_output=True,
        text=True,
        timeout=timeout,
    )


def main():
    checks = 0

    def check(cond, msg):
        nonlocal checks
        checks += 1
        if not cond:
            raise AssertionError(msg)

    with tempfile.TemporaryDirectory(prefix="dwlctl-t.") as tmp:
        os.chmod(tmp, 0o700)
        runtime_dir = os.path.join(tmp, "run")
        os.mkdir(runtime_dir, 0o700)
        display = "wayland-test-0"
        sock_path = os.path.join(runtime_dir, f"dwl-{display}.sock")

        binary = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else compile_dwlctl(tmp)

        # 1. --help and -h work without env vars.
        for flag in ("--help", "-h"):
            r = run_ctl(binary, [flag])
            check(r.returncode == 0 and "Usage: dwlctl" in r.stdout and r.stderr == "",
                  f"{flag} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 2. Invalid arguments and token validation (no socket needed).
        r = run_ctl(binary, [], runtime_dir, display)
        check(r.returncode != 0 and r.stdout == "", "no args must fail")

        for bad in ("", "a b", "a\tb", "a\nb", "a\x01b", "caf\u00e9"):
            r = run_ctl(binary, [bad], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "", f"bad token {bad!r} must fail")

        r = run_ctl(binary, ["a" * 254], runtime_dir, display)
        check(r.returncode != 0 and "exceeds" in r.stderr, "257-byte request must fail")

        # 3. Environment validation.
        r = run_ctl(binary, ["clients"], None, display)
        check(r.returncode != 0 and "XDG_RUNTIME_DIR" in r.stderr, "missing XDG_RUNTIME_DIR")

        r = run_ctl(binary, ["clients"], "relative/path", display)
        check(r.returncode != 0 and "absolute" in r.stderr, "relative XDG_RUNTIME_DIR")

        r = run_ctl(binary, ["clients"], runtime_dir, None)
        check(r.returncode != 0 and "WAYLAND_DISPLAY" in r.stderr, "missing WAYLAND_DISPLAY")

        for bad_disp in ("sub/wayland-0", "../wayland-0", ".", "..", "way 0"):
            r = run_ctl(binary, ["clients"], runtime_dir, bad_disp)
            check(r.returncode != 0 and "WAYLAND_DISPLAY" in r.stderr,
                  f"bad WAYLAND_DISPLAY {bad_disp!r} must fail")

        r = run_ctl(binary, ["clients"], runtime_dir, display)
        check(r.returncode != 0 and "connect" in r.stderr, "missing socket must fail")

        # 4. Standard ok:true queries and actions + exact wire format verification.
        replies = {
            b"v1 clients": b'{"ok":true,"clients":[]}',
            b"v1 outputs": b'{"ok":true,"outputs":[{"id":1}]}',
            b"v1 tags": b'{"ok":true,"tags":[]}',
            b"v1 bindings": b'{"ok":true,"bindings":[]}',
            b"v1 capabilities": b'{"ok":true,"version":"v1"}',
            b"v1 swap 42 left": b'{"ok":true,"changed":true}',
            b"v1 focus 7 up": b'{"ok":true,"focused":7}',
            b"v1 badcmd": b'{"ok":false,"error":"unknown"}',
            b"v1 malformed": b'{"status":"bad"}',
            b"v1 nulreply": b'{"ok":true,"x":"\x00"}',
        }

        def handle_std(conn, data):
            if data == b"v1 exactmax":
                prefix = b'{"ok":true,"pad":"'
                suffix = b'"}'
                pad = b"x" * (IPC_REPLY_MAX - len(prefix) - len(suffix))
                conn.send(prefix + pad + suffix)
            elif data == b"v1 trunc":
                conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 262144)
                prefix = b'{"ok":true,"pad":"'
                suffix = b'"}'
                pad = b"x" * (IPC_REPLY_MAX + 1 - len(prefix) - len(suffix))
                conn.send(prefix + pad + suffix)
            elif data == b"v1 eof":
                return
            elif data == b"v1 stall":
                time.sleep(2.6)
            elif len(data) == 256 and data.startswith(b"v1 "):
                conn.send(b'{"ok":true,"len":256}')
            else:
                conn.send(replies[data])

        srv = FakeServer(sock_path, handle_std)
        try:
            for argv, wire in (
                (["clients"], b"v1 clients"),
                (["outputs"], b"v1 outputs"),
                (["tags"], b"v1 tags"),
                (["bindings"], b"v1 bindings"),
                (["capabilities"], b"v1 capabilities"),
                (["swap", "42", "left"], b"v1 swap 42 left"),
                (["focus", "7", "up"], b"v1 focus 7 up"),
            ):
                r = run_ctl(binary, argv, runtime_dir, display)
                expected_out = replies[wire].decode("utf-8") + "\n"
                check(r.returncode == 0 and r.stdout == expected_out and r.stderr == "",
                      f"{argv} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
                check(srv.received[-1] == wire,
                      f"wire mismatch: got {srv.received[-1]!r} want {wire!r}")

            # 5. Exact IPC_REQUEST_MAX (256 bytes: "v1 " + 253 bytes) succeeds.
            r = run_ctl(binary, ["a" * 253], runtime_dir, display)
            check(r.returncode == 0 and r.stdout == '{"ok":true,"len":256}\n' and r.stderr == "",
                  f"256-byte exact request failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 6. {"ok":false,...} prints JSON + newline to stdout and exits nonzero.
            r = run_ctl(binary, ["badcmd"], runtime_dir, display)
            check(r.returncode == 1 and r.stdout == '{"ok":false,"error":"unknown"}\n'
                  and r.stderr == "",
                  f"ok:false failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 6. Exact IPC_REPLY_MAX succeeds cleanly.
            r = run_ctl(binary, ["exactmax"], runtime_dir, display)
            check(r.returncode == 0 and len(r.stdout) == IPC_REPLY_MAX + 1
                  and r.stdout.startswith('{"ok":true,"pad":"') and r.stdout.endswith('"}\n'),
                  f"exactmax failed: rc={r.returncode} len={len(r.stdout)} err={r.stderr!r}")

            # 7. MSG_TRUNC (> IPC_REPLY_MAX) fails without printing partial JSON.
            r = run_ctl(binary, ["trunc"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "" and "truncated" in r.stderr,
                  f"MSG_TRUNC failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 8. Malformed prefix, embedded NUL, and peer EOF fail cleanly.
            r = run_ctl(binary, ["malformed"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "" and "malformed" in r.stderr,
                  f"malformed failed: rc={r.returncode} err={r.stderr!r}")

            r = run_ctl(binary, ["nulreply"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "" and "NUL" in r.stderr,
                  f"nulreply failed: rc={r.returncode} err={r.stderr!r}")

            r = run_ctl(binary, ["eof"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "" and "empty" in r.stderr,
                  f"eof failed: rc={r.returncode} err={r.stderr!r}")

            # 9. Bounded timeout on stalled peer.
            t0 = time.monotonic()
            r = run_ctl(binary, ["stall"], runtime_dir, display, timeout=6.0)
            elapsed = time.monotonic() - t0
            check(r.returncode != 0 and r.stdout == "" and "timed out" in r.stderr
                  and 1.5 <= elapsed <= 4.5,
                  f"timeout failed: rc={r.returncode} elapsed={elapsed:.2f}s err={r.stderr!r}")
        finally:
            srv.close()

        check(not srv.errors, f"server errors: {srv.errors}")

    print(f"dwlctl tests: {checks} checks, 0 failures")
    return 0


if __name__ == "__main__":
    sys.exit(main())
