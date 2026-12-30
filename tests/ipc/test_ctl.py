#!/usr/bin/env python3
"""Standalone tests for src/ipc/dwlctl.c against a private fake SEQPACKET server and offline config check."""

import os
import re
import select
import shlex
import socket
import subprocess
import sys
import tempfile
import threading
import time

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DWLCTL_SRC = os.path.join(REPO_ROOT, "src", "ipc", "dwlctl.c")
CONFIG_SRCS = [
    os.path.join(REPO_ROOT, "src", "config", f"{name}.c")
    for name in ("read", "parse", "load", "chord", "bindings", "rules", "match")
]
TOMLC17_SRC = os.path.join(REPO_ROOT, "src", "vendor", "tomlc17", "tomlc17.c")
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
    tomlc17_obj = os.path.join(build_dir, "tomlc17.o")
    cc = os.environ.get("CC", "cc")
    cflags = shlex.split(os.environ.get("CFLAGS", ""))
    ldflags = shlex.split(os.environ.get("LDFLAGS", ""))

    missing = [p for p in (DWLCTL_SRC, *CONFIG_SRCS, TOMLC17_SRC) if not os.path.isfile(p)]
    if missing:
        raise RuntimeError("missing sources for standalone dwlctl build: " + ", ".join(missing))

    vendor_cmd = [
        cc,
        "-std=c17",
        "-O1",
        "-g",
        "-Wall",
        "-Wextra",
        *cflags,
        "-c",
        TOMLC17_SRC,
        "-o",
        tomlc17_obj,
    ]
    res = subprocess.run(vendor_cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"tomlc17 compile failed:\n{res.stderr}")

    cmd = [
        cc,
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
        *CONFIG_SRCS,
        tomlc17_obj,
        *ldflags,
        "-o",
        out,
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"compile failed:\n{res.stderr}")
    return out


def make_env(runtime_dir=None, display=None, xdg_config_home=None, home=None):
    env = {"PATH": os.environ.get("PATH", "/usr/bin:/bin")}
    for k in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS"):
        if k in os.environ:
            env[k] = os.environ[k]
    if runtime_dir is not None:
        env["XDG_RUNTIME_DIR"] = runtime_dir
    if display is not None:
        env["WAYLAND_DISPLAY"] = display
    if xdg_config_home is not None:
        env["XDG_CONFIG_HOME"] = xdg_config_home
    if home is not None:
        env["HOME"] = home
    return env


def run_ctl(binary, args, runtime_dir=None, display=None, timeout=5.0,
            xdg_config_home=None, home=None):
    return subprocess.run(
        [binary, *args],
        env=make_env(runtime_dir, display, xdg_config_home, home),
        capture_output=True,
        text=True,
        timeout=timeout,
    )


def read_line_timeout(stream, timeout):
    ready, _, _ = select.select([stream], [], [], timeout)
    if not ready:
        return None
    return stream.readline()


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

        # 1. --help and -h work without env vars and list all commands.
        for flag in ("--help", "-h"):
            r = run_ctl(binary, [flag])
            check(r.returncode == 0 and "Usage: dwlctl" in r.stdout
                  and "view|toggleview <output-id> <mask>" in r.stdout
                  and "focus|swap|resize <client-id>" in r.stdout
                  and "layout <output-id> <tile|monocle|floating|centered|previous>" in r.stdout
                  and "gaps <output-id> <on|off|toggle>" in r.stdout
                  and "floating|fullscreen <client-id> <on|off|toggle>" in r.stdout
                  and "batch <op id value>... (1-8: layout|gaps|floating|fullscreen|resize)" in r.stdout
                  and "inspect <client-id>" in r.stdout
                  and "previous <output-id>" in r.stdout
                  and "subscribe" in r.stdout
                  and "reload" in r.stdout
                  and "config check [path]" in r.stdout
                  and "config show" in r.stdout
                  and r.stderr == "",
                  f"{flag} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 2. Invalid arguments and token validation (no socket needed).
        r = run_ctl(binary, [], runtime_dir, display)
        check(r.returncode != 0 and r.stdout == "", "no args must fail")

        for bad in ("", "a b", "a\tb", "a\nb", "a\x01b", "caf\u00e9"):
            r = run_ctl(binary, [bad], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "", f"bad token {bad!r} must fail")

        for bad_argv in (
            ["toggleview", "1", "2 3"],
            ["toggleview", "1", ""],
            ["previous", "1\n"],
            ["reload", "a b"],
            ["reload", "a\nb"],
            ["batch", "gaps", "1", "on off"],
        ):
            r = run_ctl(binary, bad_argv, runtime_dir, display)
            check(r.returncode != 0 and r.stdout == "", f"bad argv {bad_argv!r} must fail")

        r = run_ctl(binary, ["a" * 254], runtime_dir, display)
        check(r.returncode != 0 and "exceeds" in r.stderr, "257-byte request must fail")

        r = run_ctl(binary, ["batch", *["gaps", "1", "toggle"] * 20], runtime_dir, display)
        check(r.returncode != 0 and r.stdout == "" and "exceeds" in r.stderr,
              f"overlong batch must fail locally: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 3. Environment validation.
        for argv in (["clients"], ["reload"], ["config", "show"], ["batch", "gaps", "1", "off"]):
            r = run_ctl(binary, argv, None, display)
            check(r.returncode != 0 and "XDG_RUNTIME_DIR" in r.stderr,
                  f"missing XDG_RUNTIME_DIR for {argv}")

            r = run_ctl(binary, argv, runtime_dir, None)
            check(r.returncode != 0 and "WAYLAND_DISPLAY" in r.stderr,
                  f"missing WAYLAND_DISPLAY for {argv}")

        r = run_ctl(binary, ["clients"], "relative/path", display)
        check(r.returncode != 0 and "absolute" in r.stderr, "relative XDG_RUNTIME_DIR")

        for bad_disp in ("sub/wayland-0", "../wayland-0", ".", "..", "way 0"):
            r = run_ctl(binary, ["clients"], runtime_dir, bad_disp)
            check(r.returncode != 0 and "WAYLAND_DISPLAY" in r.stderr,
                  f"bad WAYLAND_DISPLAY {bad_disp!r} must fail")

        r = run_ctl(binary, ["clients"], runtime_dir, display)
        check(r.returncode != 0 and "connect" in r.stderr, "missing socket must fail")

        # 4. Standard ok:true queries and actions + exact wire format verification.
        reload_reply = [b'{"ok":true,"changed":true}']
        config_show_reply = [
            b'{"ok":true,"watching":true,"gaps":{"inner":6,"outer":8,"smart":true}}'
        ]
        replies = {
            b"v1 inspect 42": b'{"ok":true,"id":"42","placement":{},"style":{}}',
            b"v1 clients": b'{"ok":true,"clients":[]}',
            b"v1 outputs": b'{"ok":true,"outputs":[{"id":1}]}',
            b"v1 tags": b'{"ok":true,"tags":[]}',
            b"v1 bindings": b'{"ok":true,"bindings":[]}',
            b"v1 capabilities": b'{"ok":true,"version":"v1"}',
            b"v1 layout 1 centered": b'{"ok":true,"changed":true}',
            b"v1 gaps 1 toggle": b'{"ok":true,"changed":true}',
            b"v1 fullscreen 42 on": b'{"ok":true,"changed":true}',
            b"v1 floating 42 off": b'{"ok":true,"changed":true}',
            b"v1 resize 42 down": b'{"ok":true,"changed":true}',
            b"v1 batch gaps 1 off layout 1 centered resize 42 right": b'{"ok":true,"changed":true}',
            b"v1 batch gaps 1 on gaps 1 off": b'{"ok":true,"changed":false}',
            b"v1 batch gaps 1 off resize 42 right": b'{"ok":false,"error":"blocked","failed":2}',
            b"v1 batch layout 99 tile": b'{"ok":false,"error":"invalid_target","failed":1}',
            b"v1 batch gaps 1 toggle": b'{"ok":false,"error":"locked"}',
            b"v1 batch": b'{"ok":false,"error":"invalid_request"}',
            b"v1 batch gaps 1": b'{"ok":false,"error":"invalid_request"}',
            b"v1 batch swap 42 left": b'{"ok":false,"error":"invalid_request"}',
            b"v1 batch" + b" gaps 1 on" * 9: b'{"ok":false,"error":"invalid_request"}',
            b"v1 swap 42 left": b'{"ok":true,"changed":true}',
            b"v1 focus 7 up": b'{"ok":true,"focused":7}',
            b"v1 view 1 2": b'{"ok":true,"changed":true}',
            b"v1 view 1 9999": b'{"ok":false,"error":"invalid_mask"}',
            b"v1 toggleview 1 4": b'{"ok":true,"changed":true}',
            b"v1 toggleview 1 0": b'{"ok":false,"error":"invalid_request"}',
            b"v1 toggleview 1 1": b'{"ok":false,"error":"invalid_mask"}',
            b"v1 toggleview 1 9999": b'{"ok":false,"error":"invalid_mask"}',
            b"v1 toggleview 99 4": b'{"ok":false,"error":"unknown_output"}',
            b"v1 toggleview 1": b'{"ok":false,"error":"invalid_request"}',
            b"v1 previous 1": b'{"ok":true,"changed":true}',
            b"v1 previous 2": b'{"ok":true,"changed":false}',
            b"v1 previous 99": b'{"ok":false,"error":"unknown_output"}',
            b"v1 previous": b'{"ok":false,"error":"invalid_request"}',
            b"v1 previous 1 2": b'{"ok":false,"error":"invalid_request"}',
            b"v1 reload /tmp/other.toml": b'{"ok":false,"error":"invalid_request"}',
            b"v1 subscribe extra": b'{"ok":false,"error":"invalid_request"}',
            b"v1 badcmd": b'{"ok":false,"error":"unknown"}',
            b"v1 malformed": b'{"status":"bad"}',
            b"v1 nulreply": b'{"ok":true,"x":"\x00"}',
        }
        hold_one_shot = [False]
        release_hold = threading.Event()
        hold_done = threading.Event()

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
            elif data == b"v1 reload":
                conn.send(reload_reply[0])
                if hold_one_shot[0]:
                    release_hold.wait(timeout=3.0)
                    hold_done.set()
            elif data == b"v1 config show":
                conn.send(config_show_reply[0])
                if hold_one_shot[0]:
                    release_hold.wait(timeout=3.0)
                    hold_done.set()
            elif len(data) == 256 and data.startswith(b"v1 "):
                conn.send(b'{"ok":true,"len":256}')
            else:
                conn.send(replies[data])
                if hold_one_shot[0]:
                    release_hold.wait(timeout=3.0)
                    hold_done.set()

        srv = FakeServer(sock_path, handle_std)
        try:
            for argv, wire in (
                (["clients"], b"v1 clients"),
                (["inspect", "42"], b"v1 inspect 42"),
                (["outputs"], b"v1 outputs"),
                (["tags"], b"v1 tags"),
                (["bindings"], b"v1 bindings"),
                (["capabilities"], b"v1 capabilities"),
                (["layout", "1", "centered"], b"v1 layout 1 centered"),
                (["gaps", "1", "toggle"], b"v1 gaps 1 toggle"),
                (["fullscreen", "42", "on"], b"v1 fullscreen 42 on"),
                (["floating", "42", "off"], b"v1 floating 42 off"),
                (["resize", "42", "down"], b"v1 resize 42 down"),
                (["batch", "gaps", "1", "off", "layout", "1", "centered", "resize", "42", "right"],
                 b"v1 batch gaps 1 off layout 1 centered resize 42 right"),
                (["batch", "gaps", "1", "on", "gaps", "1", "off"],
                 b"v1 batch gaps 1 on gaps 1 off"),
                (["swap", "42", "left"], b"v1 swap 42 left"),
                (["focus", "7", "up"], b"v1 focus 7 up"),
                (["view", "1", "2"], b"v1 view 1 2"),
                (["toggleview", "1", "4"], b"v1 toggleview 1 4"),
                (["previous", "1"], b"v1 previous 1"),
                (["previous", "2"], b"v1 previous 2"),
            ):
                r = run_ctl(binary, argv, runtime_dir, display)
                expected_out = replies[wire].decode("utf-8") + "\n"
                check(r.returncode == 0 and r.stdout == expected_out and r.stderr == "",
                      f"{argv} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
                check(srv.received[-1] == wire,
                      f"wire mismatch: got {srv.received[-1]!r} want {wire!r}")

            # 4a. reload and config show success and error replies.
            for payload, expected_rc in (
                (b'{"ok":true,"changed":true}', 0),
                (b'{"ok":true,"changed":false}', 0),
                (b'{"ok":false,"error":"config"}', 1),
                (b'{"ok":false,"error":"locked"}', 1),
            ):
                reload_reply[0] = payload
                r = run_ctl(binary, ["reload"], runtime_dir, display)
                expected_out = payload.decode("utf-8") + "\n"
                check(r.returncode == expected_rc and r.stdout == expected_out and r.stderr == "",
                      f"reload {payload!r} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
                check(srv.received[-1] == b"v1 reload",
                      f"reload wire mismatch: got {srv.received[-1]!r}")
            reload_reply[0] = b'{"ok":true,"changed":true}'

            for payload, expected_rc in (
                (b'{"ok":true,"watching":true,"gaps":{"inner":6,"outer":8,"smart":true}}', 0),
                (b'{"ok":true,"watching":false,"gaps":{"inner":0,"outer":0,"smart":false}}', 0),
                (b'{"ok":false,"error":"locked"}', 1),
            ):
                config_show_reply[0] = payload
                r = run_ctl(binary, ["config", "show"], runtime_dir, display)
                expected_out = payload.decode("utf-8") + "\n"
                check(r.returncode == expected_rc and r.stdout == expected_out and r.stderr == "",
                      f"config show {payload!r} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
                check(srv.received[-1] == b"v1 config show",
                      f"config show wire mismatch: got {srv.received[-1]!r}")
            config_show_reply[0] = b'{"ok":true,"watching":true,"gaps":{"inner":6,"outer":8,"smart":true}}'

            n_recv = len(srv.received)
            r = run_ctl(binary, ["config", "show", "extra"], runtime_dir, display)
            check(r.returncode == 2 and r.stdout == "" and "Usage: dwlctl" in r.stderr
                  and len(srv.received) == n_recv,
                  f"config show extra contacted server: rc={r.returncode} err={r.stderr!r}")

            # 4b. toggleview, previous, reload, config show and batch are strictly one-shot (exit before peer closes).
            hold_one_shot[0] = True
            try:
                for argv, wire, expected_payload in (
                    (["toggleview", "1", "4"], b"v1 toggleview 1 4", replies[b"v1 toggleview 1 4"]),
                    (["previous", "1"], b"v1 previous 1", replies[b"v1 previous 1"]),
                    (["reload"], b"v1 reload", reload_reply[0]),
                    (["config", "show"], b"v1 config show", config_show_reply[0]),
                    (["batch", "gaps", "1", "off", "layout", "1", "centered", "resize", "42", "right"],
                     b"v1 batch gaps 1 off layout 1 centered resize 42 right",
                     replies[b"v1 batch gaps 1 off layout 1 centered resize 42 right"]),
                ):
                    release_hold.clear()
                    hold_done.clear()
                    t0 = time.monotonic()
                    try:
                        r = run_ctl(binary, argv, runtime_dir, display, timeout=2.0)
                    finally:
                        release_hold.set()
                        hold_done.wait(timeout=2.0)
                    elapsed = time.monotonic() - t0
                    expected_out = expected_payload.decode("utf-8") + "\n"
                    check(r.returncode == 0 and r.stdout == expected_out
                          and r.stderr == "" and elapsed < 1.0,
                          f"one-shot {argv} failed: rc={r.returncode} elapsed={elapsed:.2f}s "
                          f"out={r.stdout!r} err={r.stderr!r}")
                    check(srv.received[-1] == wire,
                          f"one-shot wire mismatch for {argv}: got {srv.received[-1]!r}")
            finally:
                hold_one_shot[0] = False
                release_hold.set()

            # 5. Exact IPC_REQUEST_MAX (256 bytes: "v1 " + 253 bytes) succeeds.
            r = run_ctl(binary, ["a" * 253], runtime_dir, display)
            check(r.returncode == 0 and r.stdout == '{"ok":true,"len":256}\n' and r.stderr == "",
                  f"256-byte exact request failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 6. {"ok":false,...} prints JSON + newline to stdout and exits nonzero
            #    (including rejected view, toggleview, previous, reload with path, and non-exact subscribe).
            for argv, wire in (
                (["badcmd"], b"v1 badcmd"),
                (["view", "1", "9999"], b"v1 view 1 9999"),
                (["toggleview", "1", "0"], b"v1 toggleview 1 0"),
                (["toggleview", "1", "1"], b"v1 toggleview 1 1"),
                (["toggleview", "1", "9999"], b"v1 toggleview 1 9999"),
                (["toggleview", "99", "4"], b"v1 toggleview 99 4"),
                (["toggleview", "1"], b"v1 toggleview 1"),
                (["previous", "99"], b"v1 previous 99"),
                (["previous"], b"v1 previous"),
                (["previous", "1", "2"], b"v1 previous 1 2"),
                (["reload", "/tmp/other.toml"], b"v1 reload /tmp/other.toml"),
                (["batch", "gaps", "1", "off", "resize", "42", "right"],
                 b"v1 batch gaps 1 off resize 42 right"),
                (["batch", "layout", "99", "tile"], b"v1 batch layout 99 tile"),
                (["batch", "gaps", "1", "toggle"], b"v1 batch gaps 1 toggle"),
                (["batch"], b"v1 batch"),
                (["batch", "gaps", "1"], b"v1 batch gaps 1"),
                (["batch", "swap", "42", "left"], b"v1 batch swap 42 left"),
                (["batch", *["gaps", "1", "on"] * 9], b"v1 batch" + b" gaps 1 on" * 9),
                (["subscribe", "extra"], b"v1 subscribe extra"),
            ):
                r = run_ctl(binary, argv, runtime_dir, display)
                expected_out = replies[wire].decode("utf-8") + "\n"
                check(r.returncode == 1 and r.stdout == expected_out and r.stderr == "",
                      f"ok:false {argv} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
                check(srv.received[-1] == wire,
                      f"wire mismatch for {argv}: got {srv.received[-1]!r}")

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

        # 10. Streaming subscribe: immediate flushed ready, delayed (>2s) state, EOF exit nonzero.
        sub_mode = ["delayed_eof"]

        def handle_sub(conn, data):
            if data != b"v1 subscribe":
                conn.send(b'{"ok":false,"error":"unexpected"}')
                return
            mode = sub_mode[0]
            if mode == "delayed_eof":
                conn.send(b'{"ok":true,"event":"ready"}')
                time.sleep(2.3)
                conn.send(b'{"ok":true,"event":"state"}')
                return
            if mode == "first_false":
                conn.send(b'{"ok":false,"error":"locked"}')
                return
            if mode == "first_timeout":
                time.sleep(2.6)
                return
            if mode == "second_trunc":
                conn.send(b'{"ok":true,"event":"ready"}')
                conn.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 262144)
                prefix = b'{"ok":true,"pad":"'
                suffix = b'"}'
                pad = b"x" * (IPC_REPLY_MAX + 1 - len(prefix) - len(suffix))
                conn.send(prefix + pad + suffix)
                return
            if mode == "second_malformed":
                conn.send(b'{"ok":true,"event":"ready"}')
                conn.send(b"not-json")
                return
            if mode == "second_false":
                conn.send(b'{"ok":true,"event":"ready"}')
                conn.send(b'{"ok":false,"error":"locked"}')
                return

        sub_srv = FakeServer(sock_path, handle_sub)
        try:
            # 10a. Flushed ready line, delayed second event (>2s timeout), then EOF -> nonzero.
            sub_mode[0] = "delayed_eof"
            proc = subprocess.Popen(
                [binary, "subscribe"],
                env=make_env(runtime_dir, display),
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            try:
                t_start = time.monotonic()
                line1 = read_line_timeout(proc.stdout, 1.0)
                t_ready = time.monotonic() - t_start
                check(line1 == '{"ok":true,"event":"ready"}\n' and t_ready < 1.0,
                      f"subscribe ready not flushed promptly: line1={line1!r} t={t_ready:.2f}s")
                check(proc.poll() is None, "subscribe exited prematurely after ready")

                line2 = read_line_timeout(proc.stdout, 4.0)
                t_second = time.monotonic() - t_start
                check(line2 == '{"ok":true,"event":"state"}\n' and t_second >= 2.1,
                      f"subscribe delayed state failed: line2={line2!r} t={t_second:.2f}s")

                rest_out, err = proc.communicate(timeout=2.0)
                check(proc.returncode != 0 and rest_out == "" and "empty" in err,
                      f"subscribe EOF failed: rc={proc.returncode} rest={rest_out!r} err={err!r}")
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait()

            # 10b. First reply {"ok":false,...} prints line and exits 1 without streaming.
            sub_mode[0] = "first_false"
            r = run_ctl(binary, ["subscribe"], runtime_dir, display)
            check(r.returncode == 1 and r.stdout == '{"ok":false,"error":"locked"}\n'
                  and r.stderr == "",
                  f"subscribe first_false failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 10c. First reply timeout is bounded.
            sub_mode[0] = "first_timeout"
            t0 = time.monotonic()
            r = run_ctl(binary, ["subscribe"], runtime_dir, display, timeout=6.0)
            elapsed = time.monotonic() - t0
            check(r.returncode != 0 and r.stdout == "" and "timed out" in r.stderr
                  and 1.5 <= elapsed <= 4.5,
                  f"subscribe first_timeout failed: rc={r.returncode} t={elapsed:.2f}s err={r.stderr!r}")

            # 10d. Mid-stream MSG_TRUNC exits nonzero without partial second line.
            sub_mode[0] = "second_trunc"
            r = run_ctl(binary, ["subscribe"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == '{"ok":true,"event":"ready"}\n'
                  and "truncated" in r.stderr,
                  f"subscribe second_trunc failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 10e. Mid-stream malformed packet exits nonzero.
            sub_mode[0] = "second_malformed"
            r = run_ctl(binary, ["subscribe"], runtime_dir, display)
            check(r.returncode != 0 and r.stdout == '{"ok":true,"event":"ready"}\n'
                  and "malformed" in r.stderr,
                  f"subscribe second_malformed failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

            # 10f. Mid-stream {"ok":false,...} prints both lines and exits 1.
            sub_mode[0] = "second_false"
            r = run_ctl(binary, ["subscribe"], runtime_dir, display)
            check(r.returncode == 1
                  and r.stdout == '{"ok":true,"event":"ready"}\n{"ok":false,"error":"locked"}\n'
                  and r.stderr == "",
                  f"subscribe second_false failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")
        finally:
            sub_srv.close()

        check(not sub_srv.errors, f"sub_srv errors: {sub_srv.errors}")

        # 11. Offline `dwlctl config check [PATH]` (no socket, XDG_RUNTIME_DIR, or WAYLAND_DISPLAY).
        cfg_root = os.path.join(tmp, "cfg")
        os.mkdir(cfg_root, 0o700)

        # 11a. Wrong arity / invalid config subcommands.
        for bad_cfg_argv in (
            ["config"],
            ["config", "reload"],
            ["config", "show", "extra"],
            ["config", "check", "a", "b"],
        ):
            r = run_ctl(binary, bad_cfg_argv)
            check(r.returncode != 0 and r.stdout == "" and "Usage: dwlctl" in r.stderr,
                  f"bad config argv {bad_cfg_argv!r} failed: rc={r.returncode} "
                  f"out={r.stdout!r} err={r.stderr!r}")

        # 11b. Valid explicit files (empty, full [gaps], boundaries, path with spaces).
        space_dir = os.path.join(cfg_root, "dir with spaces")
        os.mkdir(space_dir, 0o700)
        valid_cases = (
            (os.path.join(cfg_root, "empty.toml"), ""),
            (os.path.join(cfg_root, "valid.toml"), "[gaps]\ninner = 6\nouter = 17\nsmart = false\n"),
            (os.path.join(cfg_root, "bounds.toml"), "[gaps]\ninner = 0\nouter = 256\nsmart = true\n"),
            (os.path.join(space_dir, "config.toml"), "[gaps]\ninner = 12\n"),
        )
        for cfg_path, content in valid_cases:
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            check(r.returncode == 0 and r.stdout == f"{cfg_path}: ok\n" and r.stderr == "",
                  f"valid config check {cfg_path!r} failed: rc={r.returncode} "
                  f"out={r.stdout!r} err={r.stderr!r}")

        # 11c. Missing file, empty path, and directory path diagnostics.
        missing_cfg = os.path.join(cfg_root, "does-not-exist.toml")
        r = run_ctl(binary, ["config", "check", missing_cfg])
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.startswith(f"{missing_cfg}:") and len(r.stderr.strip()) > len(missing_cfg) + 1,
              f"missing config check failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        r = run_ctl(binary, ["config", "check", ""])
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.strip() != "" and not r.stderr.startswith(":"),
              f"empty path config check failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        r = run_ctl(binary, ["config", "check", cfg_root])
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.startswith(f"{cfg_root}:") and len(r.stderr.strip()) > len(cfg_root) + 1,
              f"directory config check failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # Offline config check ignores invalid socket/display environment variables.
        r = run_ctl(binary, ["config", "check", valid_cases[1][0]],
                    runtime_dir="relative/path", display="bad/display")
        check(r.returncode == 0 and r.stdout == f"{valid_cases[1][0]}: ok\n" and r.stderr == "",
              f"offline config check with bad IPC env failed: rc={r.returncode} "
              f"out={r.stdout!r} err={r.stderr!r}")

        # 11d. Semantic and syntax error diagnostics report path:line: message on stderr.
        invalid_line_cases = (
            ("bad_range.toml", "[gaps]\ninner = 257\n", 2),
            ("bad_neg.toml", "[gaps]\nouter = -1\n", 2),
            ("bad_type.toml", '[gaps]\ninner = 4\nsmart = "yes"\n', 3),
            ("bad_key.toml", "[gaps]\nbogus = 1\n", 2),
            ("bad_syntax.toml", "[gaps]\ninner = @\n", 2),
            ("dup_key.toml", "[gaps]\ninner = 1\ninner = 2\n", 3),
        )
        for fname, content, expected_line in invalid_line_cases:
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            prefix = f"{cfg_path}:{expected_line}: "
            check(r.returncode != 0 and r.stdout == ""
                  and r.stderr.startswith(prefix)
                  and len(r.stderr.strip()) > len(prefix),
                  f"invalid config {fname} diagnostic failed: rc={r.returncode} "
                  f"out={r.stdout!r} err={r.stderr!r}")

        # 11e. Unknown section diagnostic includes path and non-empty message.
        bad_section = os.path.join(cfg_root, "bad_section.toml")
        with open(bad_section, "w", encoding="utf-8") as fh:
            fh.write("[other]\nfoo = 1\n")
        r = run_ctl(binary, ["config", "check", bad_section])
        check(r.returncode != 0 and r.stdout == ""
              and re.match(rf"^{re.escape(bad_section)}(:[1-9][0-9]*)?: .+", r.stderr) is not None,
              f"unknown section diagnostic failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 11f. XDG_CONFIG_HOME lookup takes precedence over HOME and reports resolved path.
        xdg_dir = os.path.join(cfg_root, "xdg")
        home_dir = os.path.join(cfg_root, "home")
        os.makedirs(os.path.join(xdg_dir, "dwl"), mode=0o700)
        os.makedirs(os.path.join(home_dir, ".config", "dwl"), mode=0o700)
        xdg_cfg = os.path.join(xdg_dir, "dwl", "config.toml")
        home_cfg = os.path.join(home_dir, ".config", "dwl", "config.toml")

        with open(home_cfg, "w", encoding="utf-8") as fh:
            fh.write("[gaps]\ninner = 999\n")
        with open(xdg_cfg, "w", encoding="utf-8") as fh:
            fh.write("[gaps]\ninner = 8\nouter = 4\nsmart = true\n")

        r = run_ctl(binary, ["config", "check"], xdg_config_home=xdg_dir, home=home_dir)
        check(r.returncode == 0 and r.stdout == f"{xdg_cfg}: ok\n" and r.stderr == "",
              f"XDG valid lookup failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        with open(xdg_cfg, "w", encoding="utf-8") as fh:
            fh.write("[gaps]\nouter = 300\n")
        r = run_ctl(binary, ["config", "check"], xdg_config_home=xdg_dir, home=home_dir)
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.startswith(f"{xdg_cfg}:2: ")
              and len(r.stderr.strip()) > len(f"{xdg_cfg}:2: "),
              f"XDG invalid lookup failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        os.unlink(xdg_cfg)
        r = run_ctl(binary, ["config", "check"], xdg_config_home=xdg_dir, home=home_dir)
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.startswith(f"{xdg_cfg}:")
              and len(r.stderr.strip()) > len(xdg_cfg) + 1,
              f"XDG missing lookup must not fall back to HOME: rc={r.returncode} "
              f"out={r.stdout!r} err={r.stderr!r}")

        # 11g. HOME/.config fallback when XDG_CONFIG_HOME is unset.
        with open(home_cfg, "w", encoding="utf-8") as fh:
            fh.write("[gaps]\nouter = 10\n")
        r = run_ctl(binary, ["config", "check"], xdg_config_home=None, home=home_dir)
        check(r.returncode == 0 and r.stdout == f"{home_cfg}: ok\n" and r.stderr == "",
              f"HOME fallback valid failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        os.unlink(home_cfg)
        r = run_ctl(binary, ["config", "check"], xdg_config_home=None, home=home_dir)
        check(r.returncode != 0 and r.stdout == ""
              and r.stderr.startswith(f"{home_cfg}:")
              and len(r.stderr.strip()) > len(home_cfg) + 1,
              f"HOME fallback missing failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 11h. Neither XDG_CONFIG_HOME nor HOME set -> clean error without crashing.
        r = run_ctl(binary, ["config", "check"], xdg_config_home=None, home=None)
        check(r.returncode != 0 and r.stdout == "" and r.stderr.strip() != "",
              f"unset XDG and HOME failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 11i. Offline `[bindings]` validation, normalized conflicts, limits, and mixed `[gaps]`.
        keys65 = [f'"Alt+{c}" = "previous"' for c in "abcdefghijklmnopqrstuvwxyz0123456789"] + [
            f'"Super+{c}" = "togglegaps"' for c in "abcdefghijklmnopqrstuvwxyz012"
        ]
        bind_valid = (
            ("bind_empty.toml", "[bindings]\n"),
            ("bind_mixed.toml", (
                "[gaps]\ninner = 6\nouter = 12\nsmart = false\n\n"
                "[bindings]\n"
                '"Alt+j" = "previous"\n'
                '"super+ctrl+g" = "togglegaps"\n'
                '"SHIFT+alt+Left" = "swap-left"\n'
                '"Alt+RETURN" = "focus-down"\n'
                '"Super+SPACE" = "focus-up"\n'
                '"Alt+1" = "focus-right"\n'
                '"Ctrl+Super+Tab" = "swap-right"\n'
            )),
            ("bind_max64.toml", "[bindings]\n" + "\n".join(keys65[:64]) + "\n"),
        )
        for fname, content in bind_valid:
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            check(r.returncode == 0 and r.stdout == f"{cfg_path}: ok\n" and r.stderr == "",
                  f"valid bindings {fname} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        conflict_cfg = os.path.join(cfg_root, "bind_conflict.toml")
        with open(conflict_cfg, "w", encoding="utf-8") as fh:
            fh.write('[bindings]\n"Alt+Shift+j" = "previous"\n'
                     '"Super+g" = "togglegaps"\n"shift+ALT+J" = "focus-left"\n')
        r = run_ctl(binary, ["config", "check", conflict_cfg])
        m = re.match(rf"^{re.escape(conflict_cfg)}:(2|4): (.+)$", r.stderr.strip())
        other_line = "2" if (m and m.group(1) == "4") else "4"
        check(r.returncode != 0 and r.stdout == "" and m is not None
              and re.search(rf"\b{other_line}\b", m.group(2)) is not None
              and re.search(r"(alt\+shift\+j|shift\+alt\+j)", m.group(2), re.I) is not None
              and re.search(r"\b(remove|delete|drop|rebind|rename|change|choose|use|keep|distinct|unique|different|once|replace)\b",
                            m.group(2), re.I) is not None,
              f"binding conflict diagnostic failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        bind_invalid = (
            ("bind_spawn.toml", '[bindings]\n"Alt+j" = "spawn"\n', 2),
            ("bind_case_act.toml", '[bindings]\n"Alt+j" = "Previous"\n', 2),
            ("bind_nomod.toml", '[bindings]\n"Ctrl+Shift+j" = "previous"\n', 2),
            ("bind_dupmod.toml", '[bindings]\n"Alt+alt+j" = "previous"\n', 2),
            ("bind_badmod.toml", '[bindings]\n"Meta+j" = "previous"\n', 2),
            ("bind_space.toml", '[bindings]\n"Alt + j" = "previous"\n', 2),
            ("bind_nontab.toml", 'bindings = "Alt+j"\n', 1),
            ("bind_valtype.toml", '[bindings]\n"Alt+j" = 123\n', 2),
            ("bind_nulkey.toml", '[bindings]\n"Alt+\\u0000j" = "previous"\n', 2),
            ("bind_nulval.toml", '[bindings]\n"Alt+j" = "previous\\u0000"\n', 2),
            ("bind_mix_badb.toml", '[gaps]\ninner = 6\n[bindings]\n"Alt+j" = "bogus"\n', 4),
            ("bind_mix_badg.toml", '[gaps]\ninner = 999\n[bindings]\n"Alt+j" = "previous"\n', 2),
        )
        for fname, content, expected_line in bind_invalid:
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            prefix = f"{cfg_path}:{expected_line}: "
            check(r.returncode != 0 and r.stdout == ""
                  and r.stderr.startswith(prefix) and len(r.stderr.strip()) > len(prefix),
                  f"invalid bindings {fname} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        over64_cfg = os.path.join(cfg_root, "bind_over64.toml")
        with open(over64_cfg, "w", encoding="utf-8") as fh:
            fh.write("[bindings]\n" + "\n".join(keys65) + "\n")
        r = run_ctl(binary, ["config", "check", over64_cfg])
        check(r.returncode != 0 and r.stdout == ""
              and re.match(rf"^{re.escape(over64_cfg)}(:[1-9][0-9]*)?: .+", r.stderr) is not None,
              f"over-64 bindings failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        # 11j. Offline `[[rules]]` validation: all fields, bounds, types, NUL, masks, limits, and mixed sections.
        rule_entry = '[[rules]]\napp_id = "foot"\nfloating = true\n'
        rules_valid = (
            ("rules_empty.toml", "rules = []\n"),
            ("rules_mixed.toml", (
                "[gaps]\ninner = 6\nouter = 12\nsmart = false\n\n"
                '[bindings]\n"Alt+j" = "previous"\n\n'
                "[[rules]]\n"
                'app_id = "foot"\n'
                'title = "caf\u00e9"\n'
                'role = "toplevel"\n'
                'output = "DP-1"\n'
                'xclass = "XTerm"\n'
                "floating = true\n"
                "tags = 1\n"
                'move_to = "HDMI-A-1"\n\n'
                "[[rules]]\n"
                f'title = "{"a" * 127}"\n'
                "floating = false\n"
                "tags = 2147483647\n"
            )),
            ("rules_max32.toml", rule_entry * 32),
        )
        for fname, content in rules_valid:
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            check(r.returncode == 0 and r.stdout == f"{cfg_path}: ok\n" and r.stderr == "",
                  f"valid rules {fname} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        rules_invalid = (
            ("rules_notarr.toml", 'rules = "bad"\n', 1),
            ("rules_nottab.toml", "rules = [1]\n", 1),
            ("rules_badkey.toml", '[[rules]]\napp_id = "foot"\nfloating = true\nbogus = 1\n', 4),
            ("rules_strtype.toml", '[[rules]]\napp_id = 42\nfloating = true\n', 2),
            ("rules_flttype.toml", '[[rules]]\napp_id = "foot"\nfloating = "yes"\n', 3),
            ("rules_tagtype.toml", '[[rules]]\napp_id = "foot"\ntags = "1"\n', 3),
            ("rules_movtype.toml", '[[rules]]\napp_id = "foot"\nmove_to = 1\n', 3),
            ("rules_emptystr.toml", '[[rules]]\napp_id = ""\nfloating = true\n', 2),
            ("rules_long128.toml", f'[[rules]]\ntitle = "{"a" * 128}"\nfloating = true\n', 2),
            ("rules_ctrl.toml", '[[rules]]\ntitle = "bad\\tval"\nfloating = true\n', 2),
            ("rules_del.toml", '[[rules]]\nmove_to = "DP-1\\u007f"\napp_id = "foot"\n', 2),
            ("rules_nulkey.toml", '[[rules]]\n"app_id\\u0000" = "foot"\nfloating = true\n', 2),
            ("rules_nulval.toml", '[[rules]]\napp_id = "foot\\u0000"\nfloating = true\n', 2),
            ("rules_tag0.toml", '[[rules]]\napp_id = "foot"\ntags = 0\n', 3),
            ("rules_tagneg.toml", '[[rules]]\napp_id = "foot"\ntags = -1\n', 3),
            ("rules_taghi.toml", '[[rules]]\napp_id = "foot"\ntags = 2147483648\n', 3),
            ("rules_mix_badr.toml",
             '[gaps]\ninner = 6\n[bindings]\n"Alt+j" = "previous"\n[[rules]]\napp_id = "foot"\ntags = 0\n', 7),
            ("rules_mix_badg.toml", '[gaps]\ninner = 999\n[[rules]]\napp_id = "foot"\nfloating = true\n', 2),
        )
        for fname, content, expected_line in rules_invalid:
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            prefix = f"{cfg_path}:{expected_line}: "
            check(r.returncode != 0 and r.stdout == ""
                  and r.stderr.startswith(prefix) and len(r.stderr.strip()) > len(prefix),
                  f"invalid rules {fname} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

        for fname, content in (
            ("rules_nomatch.toml", "[[rules]]\nfloating = true\n"),
            ("rules_noaction.toml", '[[rules]]\napp_id = "foot"\n'),
            ("rules_blanktab.toml", "[[rules]]\n"),
            ("rules_over32.toml", rule_entry * 33),
        ):
            cfg_path = os.path.join(cfg_root, fname)
            with open(cfg_path, "w", encoding="utf-8") as fh:
                fh.write(content)
            r = run_ctl(binary, ["config", "check", cfg_path])
            check(r.returncode != 0 and r.stdout == ""
                  and re.match(rf"^{re.escape(cfg_path)}(:[1-9][0-9]*)?: .+", r.stderr) is not None,
                  f"invalid rules {fname} failed: rc={r.returncode} out={r.stdout!r} err={r.stderr!r}")

    print(f"dwlctl tests: {checks} checks, 0 failures")
    return 0


if __name__ == "__main__":
    sys.exit(main())
