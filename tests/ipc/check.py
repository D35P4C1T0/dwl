"""Compare real keyboard and IPC actions in a disposable headless session."""
import json
import os
from pathlib import Path
import socket
import subprocess as sp
import sys
import tempfile
import time


def wait_for(predicate):
    deadline = time.monotonic() + 5
    while not predicate():
        if time.monotonic() > deadline:
            raise RuntimeError(f"timeout at {predicate.__code__.co_firstlineno}")
        time.sleep(.04)


def ctl(*args, error=None):
    proc = sp.run([sys.argv[2], *args], env=env, stdout=sp.PIPE, timeout=4)
    data = json.loads(proc.stdout)
    assert proc.returncode == int(error is not None) and data["ok"] == (error is None), data
    assert data.get("error") == error, data
    return data


def settled(count):
    data = ctl("clients")
    return not data["pending"] and len(data["clients"]) == count and all(
        c["geometry"]["width"] > 0 for c in data["clients"])


def peer():
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    sock.settimeout(4)
    sock.connect(str(path))
    return sock


def exercise():
    wait_for(path.is_socket)
    assert path.stat().st_mode & 0o777 == 0o600
    with peer() as idle:
        assert ctl("capabilities")["version"] == 1
        assert ctl("clients")["clients"] == []
        output = ctl("outputs")["outputs"][0]
        assert output["enabled"] and output["id"] == ctl("tags")["tags"][0]["output"]
        assert any(k["action"] == "swapdir" for k in ctl("bindings")["bindings"])
        for request in (b"v1 clients\0", b"v2 clients", b"v1 spawn shell", b"x" * 257):
            with peer() as conn:
                conn.send(request)
                assert json.loads(conn.recv(1024)) == {"ok": False, "error": "invalid_request"}
        assert idle.recv(1) == b""

    for name in ("first", "second"):
        children.append(sp.Popen(["foot", "-c", "/dev/null", "--app-id", name,
                                  "--title", 'test "title"', "sleep", "30"],
                                 env=env, stderr=sp.DEVNULL))
        wait_for(lambda: settled(len(children)))
    initial = ctl("clients")["clients"]
    origin, other = initial
    assert origin["focused"] and origin["title"] == 'test "title"', initial
    assert origin["geometry"]["x"] < other["geometry"]["x"]
    ctl("focus", output["id"], "right", error="invalid_target")
    ctl("swap", other["id"], "right", error="invalid_target")
    assert ctl("clients")["clients"] == initial
    sp.run([root / "key", "alt+shift+right"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["id"] == other["id"])
    swapped = ctl("clients")["clients"]
    assert swapped[1]["geometry"] == other["geometry"], swapped
    sp.run([root / "key", "alt+shift+left"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)
    assert ctl("swap", origin["id"], "right")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == swapped)
    assert ctl("focus", origin["id"], "left")["changed"]
    assert ctl("clients")["clients"][0]["focused"]
    children[1].terminate()
    wait_for(lambda: settled(1))
    ctl("focus", origin["id"], "left", error="invalid_target")
    assert not ctl("swap", other["id"], "right")["changed"]


with tempfile.TemporaryDirectory(prefix="dwl-ipc-", dir="/tmp") as work:
    root = Path(work)
    protocol = "virtual-keyboard-unstable-v1"
    for mode, suffix in (("client-header", "h"), ("private-code", "c")):
        dest = root / f"{protocol}-client-protocol.{suffix}"
        sp.run(["wayland-scanner", mode, f"protocols/{protocol}.xml", dest], check=True)
    flags = sp.check_output(["pkg-config", "--cflags", "--libs", "wayland-client",
                             "xkbcommon"], text=True).split()
    sp.run(["cc", "-I", root, "tests/input/vkb-send.c", dest, *flags, "-o", root / "key"],
           check=True)
    env = dict(PATH=os.environ["PATH"], HOME=work, XDG_RUNTIME_DIR=work,
               WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_HEADLESS_OUTPUTS="1")
    for key in ("ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS", "LD_LIBRARY_PATH"):
        if key in os.environ:
            env[key] = os.environ[key]
    path = root / "dwl-wayland-0.sock"
    children = []
    server = sp.Popen([sys.argv[1]], env=env, stdout=sp.DEVNULL)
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
    assert server.returncode == 0 and not path.exists()
    print("PASS IPC queries, deadlines, invalid targets, keyboard swap parity and focus")
