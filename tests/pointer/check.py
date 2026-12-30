"""Measure border, split and drop behavior on a private 1280x720 Pixman output."""
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time


def build(directory):
    sources = []
    for protocol in ("virtual-keyboard-unstable-v1", "wlr-virtual-pointer-unstable-v1"):
        for mode, suffix in (("client-header", "h"), ("private-code", "c")):
            dest = directory / f"{protocol}-client-protocol.{suffix}"
            sp.run(["wayland-scanner", mode, f"protocols/{protocol}.xml", dest], check=True)
        sources.append(dest)
    flags = sp.check_output(["pkg-config", "--cflags", "--libs", "wayland-client",
                             "xkbcommon"], text=True).split()
    sp.run(["cc", "-I", directory, "tests/input/vkb-send.c", sources[0], *flags,
            "-o", directory / "key"], check=True)
    sp.run(["cc", "-I", directory, "tests/pointer/vptr-drag.c", *sources, *flags,
            "-o", directory / "drag"], check=True)


def wait_for(predicate):
    deadline = time.monotonic() + 4
    while not predicate():
        if time.monotonic() > deadline:
            raise RuntimeError(f"timed out waiting for {predicate.__name__}")
        time.sleep(.04)


def sample():
    ppm = sp.check_output(["grim", "-t", "ppm", "-"], env=env, timeout=3)
    magic, size, depth, pixels = ppm.split(b"\n", 3)
    if (magic, size, depth) != (b"P6", b"1280 720", b"255"):
        raise RuntimeError("unexpected frame format")
    row = pixels[200 * 1280 * 3:201 * 1280 * 3]
    return [row[x:x+3] for x in range(0, len(row), 3)]


def exercise():
    wait_for(socket.is_socket)
    for name in ("first", "second"):
        children.append(sp.Popen(["foot", "-c", "/dev/null", "--app-id", name,
                                  "sleep", "30"], env=env, stderr=sp.DEVNULL))
        wait_for(lambda: f"appid {name}\n" in status.read_text())
        if name == "first":
            wait_for(lambda: len(set(sample())) == 1)
    wait_for(lambda: sample()[8] == bytes((0, 85, 119)))
    initial = sample()
    def press(*keys):
        sp.run([directory / "key", *keys], env=env, check=True, timeout=5)

    # Reload both colors, change focus, then remove the override. Sample
    # actual scene pixels so a correct inspect reply alone cannot pass.
    config = directory / ".config/dwl/config.toml"
    config.parent.mkdir(parents=True)
    config.write_text('[[rules]]\napp_id="second"\nfocus_color="#12AB34"\nborder_color="#EF2080"\n')
    wait_for(lambda: sample()[8] == bytes.fromhex("12ab34"))
    press("alt+j")
    wait_for(lambda: sample()[8] == bytes.fromhex("ef2080"))
    press("alt+j")
    wait_for(lambda: sample()[8] == bytes.fromhex("12ab34"))
    press("alt+r")
    wait_for(lambda: sample()[8] != bytes.fromhex("12ab34"))
    press("esc")
    wait_for(lambda: sample()[8] == bytes.fromhex("12ab34"))
    config.write_text("")
    wait_for(lambda: sample() == initial)
    print("PASS focused and inactive rule pixels, resize priority and default restoration")

    width = initial.count(initial[300])
    press("alt+r", "right")
    wait_for(lambda: sample().count(initial[300]) == width + 63)
    press("shift+right")
    wait_for(lambda: sample().count(initial[300]) == width + 75)
    press("esc")
    wait_for(lambda: sample() == initial)
    press("alt+r", "right", "return")
    wait_for(lambda: sample().count(initial[300]) == width + 63)
    press("alt+b")
    wait_for(lambda: sample().count(initial[300]) == 1278)
    press("alt+b")
    wait_for(lambda: sample().count(initial[300]) == width + 63)
    press("alt+r", "left", "return")
    wait_for(lambda: sample() == initial)
    print("PASS coarse and fine resize, rollback, commit and maximize restoration")

    press("alt+o")
    wait_for(lambda: sample()[8] == initial[8] and sample()[1271] != initial[8])
    press("alt+j", "alt+b")
    wait_for(lambda: sample()[0] == initial[8] and sample()[300] != initial[300])
    press("alt+e")
    wait_for(lambda: len(set(sample())) == 1)
    press("alt+e", "alt+b", "alt+j", "alt+o")
    wait_for(lambda: sample() == initial)
    print("PASS pinned tile above maximized window, below fullscreen, then restored")

    base = [directory / "drag", "--socket", socket, "--from", "300,200", "--button"]
    sp.run([*base, "right", "--to", "400,200"], env=env, check=True, timeout=5)
    wait_for(lambda: sample().count(initial[300]) == initial.count(initial[300]) + 100)
    wider = sample()
    for disconnect in (True, False):
        held = sp.Popen([*base, "left", "--to", "1100,200", "--wait-release"],
                        stdin=sp.PIPE, stdout=sp.PIPE, env=env)
        children.append(held)
        if held.stdout.readline() != b"VPTR_HELD\n":
            raise RuntimeError("pointer did not reach target")
        wait_for(lambda: sample()[1100][2] > wider[1100][2] + 30)
        if disconnect:
            held.terminate()
            held.wait(timeout=3)
            wait_for(lambda: sample() == wider)
    held.communicate(b"\n", timeout=5)
    if held.returncode:
        raise RuntimeError("drop failed")
    wait_for(lambda: sample()[8] != initial[8] and sample()[1271] == initial[8])
    if status.read_text().rsplit("appid ", 1)[-1].splitlines()[0] != "second":
        raise RuntimeError("drop moved focus off the dragged window")
    print("PASS smart borders, split width, preview, pointer disconnect and tile swap")


with tempfile.TemporaryDirectory(prefix="dwl-pointer-", dir="/tmp") as tmp:
    directory = Path(tmp)
    socket = directory / "wayland-0"
    status = directory / "status"
    build(directory)
    env = dict(PATH=os.environ["PATH"], HOME=tmp, XDG_RUNTIME_DIR=tmp,
               WLR_BACKENDS="headless", WLR_RENDERER="pixman", WLR_HEADLESS_OUTPUTS="1")
    children = []
    with status.open("w") as stream:
        server = sp.Popen([sys.argv[1], "-w"], env=env, stdout=stream)
    env["WAYLAND_DISPLAY"] = socket.name
    try:
        exercise()
    finally:
        for proc in reversed(children + [server]):
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except sp.TimeoutExpired:
                proc.kill()
                proc.wait()
    if server.returncode:
        raise RuntimeError(f"dwl exit {server.returncode}")
