"""Exercise keyboard precedence on a private headless display."""
import json
import os
from pathlib import Path
import select
import socket
import subprocess as sp
import sys
import tempfile
import time


def build():
    protocols = Path(sp.check_output(["pkg-config", "--variable=pkgdatadir",
                                      "wayland-protocols"], text=True).strip())
    xmls = [protocols / "stable/xdg-shell/xdg-shell.xml",
            protocols / "staging/xdg-dialog/xdg-dialog-v1.xml",
            protocols / "staging/ext-session-lock/ext-session-lock-v1.xml",
            Path("protocols/wlr-layer-shell-unstable-v1.xml"),
            Path("protocols/virtual-keyboard-unstable-v1.xml")]
    sources = []
    for xml in xmls:
        for mode, suffix in (("client-header", "h"), ("private-code", "c")):
            dest = root / f"{xml.stem}-client-protocol.{suffix}"
            sp.run(["wayland-scanner", mode, xml, dest], check=True)
        sources.append(dest)
    flags = sp.check_output(["pkg-config", "--cflags", "--libs", "wayland-client",
                             "xkbcommon"], text=True).split()
    for role in ("dialog", "layer", "lock", "key"):
        files = (["tests/input/vkb-send.c", sources[-1]] if role == "key" else
                 ["tests/focus/probe.c", f"tests/focus/{role}.c", *sources[:-1]])
        sp.run(["cc", "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter",
                "-I", root, *files, *flags, "-o", root / role], check=True)


def query(request):
    with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as peer:
        peer.settimeout(3)
        peer.connect(str(root / "dwl-wayland-0.sock"))
        peer.send(b"v1 " + request)
        return json.loads(peer.recv(65536))


def denied(request, reason):
    check(query(request) == {"ok": False, "error": reason},
          f"unexpected IPC access for {request}")


def press(*keys):
    sp.run([root / "key", *keys], env=env, check=True, timeout=5)


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def report(proc, initial=False):
    if not initial:
        proc.stdin.write(b"?")
        proc.stdin.flush()
    check(select.select([proc.stdout], [], [], 4)[0], f"timeout from {proc.args}")
    line = proc.stdout.readline()
    check(line, f"early exit from {proc.args}")
    return tuple(map(int, line.split()))


def start(role, **settings):
    with socket.socket(socket.AF_UNIX) as conn:
        conn.connect(str(root / "wayland-0"))
        fd = conn.fileno()
        proc = sp.Popen([root / role], pass_fds=(fd,), env=dict(env, WAYLAND_SOCKET=str(fd), **settings),
                        stdin=sp.PIPE, stdout=sp.PIPE)
    children.append(proc)
    check(report(proc, True) == (1, 0, 0), f"{role} did not receive focus")
    return proc


def finish(proc):
    proc.communicate(b"x", timeout=4)
    check(proc.returncode == 0, f"failed to close {proc.args}")


def field(name, index=2):
    rows = [line.split() for line in status.read_text().splitlines()
            if line.startswith("HEADLESS-1 " + name + " ")]
    return rows[-1][index] if rows and len(rows[-1]) > index else ""


def exercise():
    for _ in range(150):
        if (root / "wayland-0").is_socket():
            break
        time.sleep(.02)
    press("alt+1")  # Advertise keyboard capability before binding wl_keyboard.
    ordinary = start("dialog", TEST_NONMODAL="1")
    press("alt+j")
    check(report(ordinary) == (0, 1, 0), "nonmodal transient blocked its parent")
    parent = next(c for c in query(b"clients")["clients"] if c["focused"])
    check(parent["app_id"] == "focus-parent", "expected focused parent")
    denied(f"swap {parent['id']} right".encode(), "blocked")
    finish(ordinary)
    dialog = start("dialog")
    press("alt+j", "alt+s", "alt+a", "1")
    check(report(dialog) == (1, 0, 1), "modal dialog lost focus or missed input")
    check(field("appid") == "focus-dialog", "focus history moved behind the dialog")
    print("PASS modal parent focus guard")
    layer = start("layer")
    press("alt+2", "alt+j", "alt+s", "alt+a", "1")
    check(report(layer) == (1, 0, 5), "exclusive overlay missed keys")
    check(field("tags", 3) == "1", "exclusive keys switched tags")
    denied(b"focus 1 left", "blocked")
    output = query(b"outputs")["outputs"][0]["id"]
    denied(f"view {output} 2".encode(), "blocked")
    denied(f"toggleview {output} 2".encode(), "blocked")
    denied(f"previous {output}".encode(), "blocked")
    denied(b"reload", "blocked")
    with socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET) as stream:
        stream.settimeout(3)
        stream.connect(str(root / "dwl-wayland-0.sock"))
        stream.send(b"v1 subscribe")
        check(json.loads(stream.recv(1024))["event"] == "ready", "subscribe failed")
        lock = start("lock")
        for _ in range(32):
            if not stream.recv(1024):
                break
        else:
            raise RuntimeError("live stream survived lock")
    denied(b"subscribe", "locked")
    denied(f"view {output} 2".encode(), "locked")
    denied(f"toggleview {output} 2".encode(), "locked")
    denied(f"previous {output}".encode(), "locked")
    denied(b"reload", "locked")
    denied(b"clients", "locked")
    denied(b"swap 1 right", "locked")
    press("alt+2", "alt+j", "alt+s", "alt+a", "1")
    check(report(lock) == (1, 0, 5), "lock missed keys")
    check(report(layer) == (0, 1, 5), "key leaked through lock")
    check(field("tags", 3) == "1", "lock keys switched tags")
    finish(lock)
    press("1")
    check(report(layer) == (1, 1, 6), "unlock did not restore exclusive keyboard")
    finish(layer)
    press("1")
    check(report(dialog) == (1, 1, 2), "overlay dismissal did not restore dialog")
    check(not (root / "launched").exists(), "unexpected terminal launch")
    # A missing lock client must not implicitly unlock the desktop.
    crashed = start("lock")
    crashed.kill()
    crashed.wait(timeout=3)
    press("alt+2", "alt+s", "1")
    check(report(dialog) == (0, 2, 2), "dialog received keys after locker exit")
    check(field("tags", 3) == "1", "locker exit re-enabled shortcuts")
    denied(b"clients", "locked")
    replacement = start("lock")
    press("1")
    check(report(replacement) == (1, 0, 1), "replacement locker missed input")
    finish(replacement)
    press("1")
    check(report(dialog) == (1, 2, 3), "replacement unlock did not restore focus")
    finish(dialog)
    press("alt+2")
    check(field("tags", 3) == "2", "ordinary shortcuts did not recover")
    print("PASS exclusive overlay, lock, locker replacement and focus restoration")


with tempfile.TemporaryDirectory(prefix="dwl-focus-", dir="/tmp") as work:
    root = Path(work)
    build()
    status = root / "status"
    stub = root / "foot"
    stub.write_text('#!/bin/sh\ntouch "$HOME/launched"\n')
    stub.chmod(0o700)
    env = dict(PATH=work + ":" + os.environ["PATH"], HOME=work, XDG_RUNTIME_DIR=work,
               WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_HEADLESS_OUTPUTS="1")
    for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH"):
        if key in os.environ:
            env[key] = os.environ[key]
    children = []
    with status.open("w") as stream:
        server = sp.Popen([sys.argv[1]], env=env, stdout=stream)
    env["WAYLAND_DISPLAY"] = "wayland-0"
    try:
        exercise()
    finally:
        for proc in reversed([server, *children]):
            if proc.poll() is None:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except sp.TimeoutExpired:
                    proc.kill()
                    proc.wait()
    check(server.returncode == 0, "compositor failed to shut down")
