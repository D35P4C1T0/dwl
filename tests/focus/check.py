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


def write_gaps(gaps):
    tmp = cfg_path.with_suffix(".tmp")
    tmp.write_text(f"[gaps]\ninner = {gaps['inner']}\nouter = {gaps['outer']}\n"
                   f"smart = {'true' if gaps['smart'] else 'false'}\n")
    os.replace(tmp, cfg_path)


def expected_config(gaps):
    return {"ok": True, "watching": True, "gaps": gaps, "device_profiles": 0, "devices": []}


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
        check(server.poll() is None, f"compositor exited early ({server.returncode})")
        if (root / "wayland-0").is_socket() and (root / "dwl-wayland-0.sock").is_socket():
            break
        time.sleep(.02)
    check((root / "wayland-0").is_socket() and (root / "dwl-wayland-0.sock").is_socket(),
          "compositor sockets did not appear")
    check(query(b"config show") == expected_config(old_gaps),
          "unexpected initial watched config")
    press("alt+1")  # Advertise keyboard capability before binding wl_keyboard.
    ordinary = start("dialog", TEST_NONMODAL="1")
    press("alt+j")
    check(report(ordinary) == (0, 1, 0), "nonmodal transient blocked its parent")
    parent = next(c for c in query(b"clients")["clients"] if c["focused"])
    check(parent["app_id"] == "focus-parent", "expected focused parent")
    denied(f"swap {parent['id']} right".encode(), "blocked")
    denied(f"fullscreen {parent['id']} on".encode(), "blocked")
    denied(f"floating {parent['id']} toggle".encode(), "blocked")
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
    batch = f"batch gaps {output} off layout {output} centered".encode()
    check(query(batch) == {"ok": False, "error": "blocked", "failed": 1},
          "batch accepted under exclusive overlay")
    denied(b"reload", "blocked")
    denied(f"layout {output} monocle".encode(), "blocked")
    denied(f"gaps {output} off".encode(), "blocked")
    denied(b"resize 1 right", "blocked")
    denied(b"fullscreen 1 toggle", "blocked")
    denied(b"floating 1 on", "blocked")
    write_gaps(mid_gaps)
    time.sleep(0.8)
    check(query(b"config show") == expected_config(old_gaps),
          "watched config reloaded under exclusive overlay")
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
    denied(batch, "locked")
    denied(b"reload", "locked")
    denied(f"layout {output} monocle".encode(), "locked")
    denied(f"gaps {output} off".encode(), "locked")
    denied(b"resize 1 right", "locked")
    denied(b"fullscreen 1 toggle", "locked")
    denied(b"floating 1 on", "locked")
    write_gaps(new_gaps)
    denied(b"config show", "locked")
    denied(b"inspect 1", "locked")
    denied(b"clients", "locked")
    denied(b"swap 1 right", "locked")
    press("alt+2", "alt+j", "alt+s", "alt+a", "1")
    check(report(lock) == (1, 0, 5), "lock missed keys")
    check(report(layer) == (0, 1, 5), "key leaked through lock")
    check(field("tags", 3) == "1", "lock keys switched tags")
    finish(lock)
    press("1")
    check(report(layer) == (1, 1, 6), "unlock did not restore exclusive keyboard")
    time.sleep(0.7)
    check(query(b"config show") == expected_config(old_gaps),
          "watched config reloaded while overlay remained active after unlock")
    finish(layer)
    press("1")
    check(report(dialog) == (1, 1, 2), "overlay dismissal did not restore dialog")
    deadline = time.monotonic() + 3.0
    latest = None
    while time.monotonic() < deadline:
        check(server.poll() is None, f"compositor exited early ({server.returncode})")
        latest = query(b"config show")
        if latest == expected_config(new_gaps):
            break
        time.sleep(0.05)
    check(latest == expected_config(new_gaps),
          f"watched config did not apply latest values after overlay release: {latest}")
    check(not (root / "launched").exists(), "unexpected terminal launch")
    # A missing lock client must not implicitly unlock the desktop.
    crashed = start("lock")
    crashed.kill()
    crashed.wait(timeout=3)
    press("alt+2", "alt+s", "1")
    check(report(dialog) == (0, 2, 2), "dialog received keys after locker exit")
    check(field("tags", 3) == "1", "locker exit re-enabled shortcuts")
    denied(b"inspect 1", "locked")
    denied(b"clients", "locked")
    denied(b"config show", "locked")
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
    old_gaps = {"inner": 10, "outer": 14, "smart": False}
    mid_gaps = {"inner": 12, "outer": 18, "smart": True}
    new_gaps = {"inner": 16, "outer": 22, "smart": False}
    cfg_home = root / "config"
    cfg_path = cfg_home / "dwl" / "config.toml"
    cfg_path.parent.mkdir(parents=True)
    write_gaps(old_gaps)
    stub = root / "foot"
    stub.write_text('#!/bin/sh\ntouch "$HOME/launched"\n')
    stub.chmod(0o700)
    env = dict(PATH=work + ":" + os.environ["PATH"], HOME=work, XDG_RUNTIME_DIR=work,
               XDG_CONFIG_HOME=str(cfg_home),
               WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_HEADLESS_OUTPUTS="1")
    for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH"):
        if key in os.environ:
            env[key] = os.environ[key]
    children = []
    with status.open("w") as stream:
        server = sp.Popen([sys.argv[1], "-w"], env=env, stdout=stream)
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
