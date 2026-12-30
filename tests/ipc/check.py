"""Compare real keyboard and IPC actions in a disposable headless session."""
import json
import os
from pathlib import Path
import select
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


def stress_streams(output):
    stalled = []
    try:
        for i in range(8):
            conn = peer()
            stalled.append(conn)
            conn.send(b"v1 subscribe")
            assert json.loads(conn.recv(1024))["event"] == "ready"
        ctl("subscribe", error="busy")
        # Each round trip lets the compositor settle an empty view. No
        # subscriber reads events, so the kernel send buffers must fill.
        for i in range(100):
            assert ctl("view", output, str(2 if i % 2 == 0 else 1))["changed"]
        assert ctl("tags")["tags"][0]["current"] == 1
        for conn in stalled:
            packets = 0
            while packet := conn.recv(1024):
                assert json.loads(packet)["event"] == "state"
                packets += 1
            assert 0 < packets < 100
    finally:
        for conn in stalled:
            conn.close()


def stream_event(proc, name):
    assert select.select([proc.stdout], [], [], 4)[0], name
    assert json.loads(proc.stdout.readline()) == {"ok": True, "event": name}


def exercise():
    wait_for(path.is_socket)
    assert path.stat().st_mode & 0o777 == 0o600
    with peer() as idle:
        caps = ctl("capabilities")
        assert caps["version"] == 1 and "config show" in caps["queries"]
        assert ctl("config", "show") == {
            "ok": True, "watching": False, "device_profiles": 0, "devices": [],
            "gaps": {"inner": 6, "outer": 8, "smart": True}
        }
        assert {"focus", "swap", "view", "toggleview", "previous", "reload"} <= set(caps["actions"])
        assert {"layout", "gaps", "resize", "floating", "fullscreen", "batch"} <= set(caps["actions"])
        assert ctl("clients")["clients"] == []
        output = ctl("outputs")["outputs"][0]
        assert output["enabled"] and output["id"] == ctl("tags")["tags"][0]["output"]
        assert any(k["action"] == "swapdir" for k in ctl("bindings")["bindings"])
        for request in (b"v1 clients\0", b"v2 clients", b"v1 spawn shell",
                        b"v1 reload /tmp/file", b"v1 config show extra", b"x" * 257):
            with peer() as conn:
                conn.send(request)
                assert json.loads(conn.recv(1024)) == {"ok": False, "error": "invalid_request"}
        assert idle.recv(1) == b""

    stress_streams(output["id"])
    stream = sp.Popen([sys.argv[2], "subscribe"], env=env, stdout=sp.PIPE, bufsize=0)
    children.append(stream)
    stream_event(stream, "ready")
    for count, name in enumerate(("first", "second"), 1):
        children.append(sp.Popen(["foot", "-c", "/dev/null", "--app-id", name,
                                  "--title", 'test "title"', "sleep", "30"],
                                 env=env, stderr=sp.DEVNULL))
        wait_for(lambda: settled(count))
        stream_event(stream, "state")
    stream.terminate()
    stream.wait(timeout=4)
    children.remove(stream)
    initial = ctl("clients")["clients"]
    origin, other = initial
    assert origin["focused"] and origin["title"] == 'test "title"', initial
    assert origin["geometry"]["x"] < other["geometry"]["x"]
    # Invalid startup input must leave both compiled gap values intact.
    def spacing():
        left, right = [c["geometry"] for c in ctl("clients")["clients"]]
        return left["x"], right["x"] - left["x"] - left["width"]

    assert spacing() == (8, 6)
    config.write_text("[gaps]\nouter = 21\ninner = 13\n")
    assert ctl("reload")["changed"]
    wait_for(lambda: settled(2) and spacing() == (21, 13))
    config.write_text("[gaps]\nouter = 9\ninner = -1\n")
    failure = ctl("reload", error="config")
    assert failure["path"] == str(config) and failure["line"] == 3, failure
    assert "inner" in failure["message"] and spacing() == (21, 13)
    config.write_text("")
    assert ctl("reload")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)

    def tags_state():
        entry = ctl("tags")["tags"][0]
        return entry["current"], entry["previous"]

    compiled_j = [k for k in ctl("bindings")["bindings"]
                  if k["mode"] == "normal" and k["key"] == "j"]
    assert len(compiled_j) == 1 and compiled_j[0]["action"] == "focusstack", compiled_j
    alt_mod = compiled_j[0]["modifiers"]

    def alt_j_action():
        rows = [k for k in ctl("bindings")["bindings"]
                if k["mode"] == "normal" and k["key"] == "j" and k["modifiers"] == alt_mod]
        assert len(rows) == 1, rows
        return rows[0]["action"]

    config.write_text('[gaps]\nouter = 19\ninner = 11\n\n[bindings]\n"Alt+j" = "previous"\n')
    assert ctl("reload")["changed"]
    wait_for(lambda: settled(2) and spacing() == (19, 11))
    assert alt_j_action() == "previous"
    assert ctl("config", "show")["gaps"] == {"inner": 11, "outer": 19, "smart": True}

    assert ctl("view", output["id"], "2")["changed"]
    wait_for(lambda: not ctl("tags")["pending"] and tags_state() == (2, 1))
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and tags_state() == (1, 2))
    assert ctl("clients")["clients"][0]["focused"]
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: not ctl("tags")["pending"] and tags_state() == (2, 1))
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and tags_state() == (1, 2))

    config.write_text(
        '[gaps]\nouter = 5\ninner = 3\n\n[bindings]\n'
        '"Alt+Shift+j" = "togglegaps"\n"shift+alt+J" = "previous"\n'
    )
    conflict = ctl("reload", error="config")
    assert conflict["path"] == str(config) and conflict["line"] in (6, 7), conflict
    assert ("6" if conflict["line"] == 7 else "7") in conflict["message"], conflict
    assert spacing() == (19, 11) and alt_j_action() == "previous"
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: not ctl("tags")["pending"] and tags_state() == (2, 1))
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and tags_state() == (1, 2))

    config.write_text("[gaps]\nouter = 19\ninner = 11\n")
    assert ctl("reload")["changed"]
    assert alt_j_action() == "focusstack" and spacing() == (19, 11)
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][1]["focused"])
    assert tags_state() == (1, 2)
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["focused"])
    assert tags_state() == (1, 2)

    config.write_text("")
    assert ctl("reload")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)

    def tag_row():
        return ctl("tags")["tags"][0]

    out_id = output["id"]
    assert tag_row()["gaps_enabled"] is True

    # Gaps: wrong target, effective off/toggle, explicit no-ops and geometry restoration.
    ctl("gaps", origin["id"], "off", error="invalid_target")
    assert not ctl("gaps", out_id, "on")["changed"]
    assert ctl("gaps", out_id, "off")["changed"]
    wait_for(lambda: settled(2) and spacing() == (0, 0) and tag_row()["gaps_enabled"] is False)
    assert not ctl("gaps", out_id, "off")["changed"]
    assert ctl("gaps", out_id, "toggle")["changed"]
    wait_for(lambda: settled(2) and spacing() == (8, 6) and tag_row()["gaps_enabled"] is True)
    assert not ctl("gaps", out_id, "on")["changed"]

    # Layout: wrong target, explicit/previous/floating transitions, no-ops and keyboard parity.
    ctl("layout", origin["id"], "monocle", error="invalid_target")
    assert not ctl("layout", out_id, "tile")["changed"]
    assert ctl("layout", out_id, "monocle")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "[M]")
    assert not ctl("layout", out_id, "monocle")["changed"]
    ctl("resize", origin["id"], "right", error="blocked")
    assert ctl("layout", out_id, "centered")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "|M|")
    assert ctl("layout", out_id, "previous")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "[M]")
    sp.run([root / "key", "alt+u"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and tag_row()["layout"] == "|M|")
    assert not ctl("layout", out_id, "centered")["changed"]
    assert ctl("layout", out_id, "floating")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "><>")
    ctl("resize", origin["id"], "right", error="blocked")
    sp.run([root / "key", "alt+t"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and tag_row()["layout"] == "[]=" and spacing() == (8, 6))
    assert not ctl("layout", out_id, "tile")["changed"]

    # Resize: wrong targets, horizontal/vertical steps, restoration and keyboard parity.
    ctl("resize", other["id"], "right", error="invalid_target")
    ctl("resize", out_id, "right", error="invalid_target")
    w0 = ctl("clients")["clients"][0]["geometry"]["width"]
    assert ctl("resize", origin["id"], "right")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["geometry"]["width"] > w0)
    w_ipc = ctl("clients")["clients"][0]["geometry"]["width"]
    assert ctl("resize", origin["id"], "left")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["geometry"]["width"] == w0)
    sp.run([root / "key", "alt+r", "right", "return"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["geometry"]["width"] == w_ipc)
    assert ctl("resize", origin["id"], "left")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["geometry"]["width"] == w0)
    sp.run([root / "key", "alt+r"], env=env, check=True, timeout=4)
    ctl("layout", out_id, "monocle", error="blocked")
    ctl("resize", origin["id"], "right", error="blocked")
    sp.run([root / "key", "return"], env=env, check=True, timeout=4)
    assert ctl("resize", origin["id"], "up")["changed"]
    assert ctl("resize", origin["id"], "down")["changed"]

    # Floating: wrong target, on/off/toggle, no-ops, blocked resize and keyboard parity.
    ctl("floating", other["id"], "on", error="invalid_target")
    assert not ctl("floating", origin["id"], "off")["changed"]
    assert ctl("floating", origin["id"], "on")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["floating"])
    assert not ctl("floating", origin["id"], "on")["changed"]
    ctl("resize", origin["id"], "right", error="blocked")
    sp.run([root / "key", "alt+shift+space"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and not ctl("clients")["clients"][0]["floating"])
    assert not ctl("floating", origin["id"], "off")["changed"]
    assert ctl("floating", origin["id"], "toggle")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["floating"])
    assert ctl("floating", origin["id"], "off")["changed"]
    wait_for(lambda: settled(2) and not ctl("clients")["clients"][0]["floating"])

    # Fullscreen: wrong target, on/off/toggle, no-ops, blocked resize/floating and keyboard parity.
    ctl("fullscreen", other["id"], "on", error="invalid_target")
    assert not ctl("fullscreen", origin["id"], "off")["changed"]
    assert ctl("fullscreen", origin["id"], "on")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["fullscreen"]
             and ctl("clients")["clients"][0]["geometry"] == output["geometry"])
    assert not ctl("fullscreen", origin["id"], "on")["changed"]
    ctl("resize", origin["id"], "right", error="blocked")
    ctl("floating", origin["id"], "on", error="blocked")
    assert ctl("fullscreen", origin["id"], "off")["changed"]
    wait_for(lambda: settled(2) and not ctl("clients")["clients"][0]["fullscreen"])
    sp.run([root / "key", "alt+e"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["fullscreen"])
    assert not ctl("fullscreen", origin["id"], "on")["changed"]
    assert ctl("fullscreen", origin["id"], "toggle")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)

    # Atomic batches: late rejection with failed index, malformed suffix, rollback,
    # net cancellation, staged eligibility, combined apply and full restoration.
    orig_id, other_id = origin["id"], other["id"]
    for args, err, failed in (
        (("gaps", out_id, "off", "fullscreen", orig_id, "on", "floating", orig_id, "on"), "blocked", 3),
        (("gaps", out_id, "off", "floating", orig_id, "on", "resize", orig_id, "right"), "blocked", 3),
        (("layout", out_id, "monocle", "resize", orig_id, "right"), "blocked", 2),
        (("layout", out_id, "centered", "resize", orig_id, "right", "floating", other_id, "on"), "invalid_target", 3),
        (("fullscreen", orig_id, "on", "gaps", other_id, "off"), "invalid_target", 2),
    ):
        res = ctl("batch", *args, error=err)
        assert res.get("failed") == failed, res
        assert tag_row()["layout"] == "[]=" and tag_row()["gaps_enabled"] is True
        assert ctl("clients")["clients"] == initial
    for bad in (("gaps", out_id, "off", "resize", orig_id, "bogus"),
                ("gaps", out_id, "off", "extra")):
        res = ctl("batch", *bad, error="invalid_request")
        assert "failed" not in res and tag_row()["gaps_enabled"] is True, res
        assert ctl("clients")["clients"] == initial
    for noop in (
        ("gaps", out_id, "off", "floating", orig_id, "on", "floating", orig_id, "off", "gaps", out_id, "on"),
        ("fullscreen", orig_id, "on", "fullscreen", orig_id, "off", "resize", orig_id, "up", "resize", orig_id, "down"),
        ("resize", orig_id, "right", "resize", orig_id, "left"),
    ):
        assert not ctl("batch", *noop)["changed"]
        assert tag_row()["gaps_enabled"] is True and ctl("clients")["clients"] == initial
    assert ctl("fullscreen", orig_id, "on")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["fullscreen"])
    assert ctl("batch", "fullscreen", orig_id, "off", "floating", orig_id, "on")["changed"]
    wait_for(lambda: settled(2) and not ctl("clients")["clients"][0]["fullscreen"]
             and ctl("clients")["clients"][0]["floating"])
    assert ctl("batch", "gaps", out_id, "off", "layout", out_id, "centered",
               "floating", orig_id, "off", "resize", orig_id, "right")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "|M|"
             and tag_row()["gaps_enabled"] is False and spacing() == (0, 0)
             and not ctl("clients")["clients"][0]["floating"]
             and ctl("clients")["clients"][0]["geometry"]["width"] > w0)
    assert ctl("batch", "gaps", out_id, "on", "layout", out_id, "tile", "resize", orig_id, "left")["changed"]
    wait_for(lambda: settled(2) and tag_row()["layout"] == "[]="
             and tag_row()["gaps_enabled"] is True and ctl("clients")["clients"] == initial)

    ctl("focus", output["id"], "right", error="invalid_target")
    ctl("swap", other["id"], "right", error="invalid_target")
    assert ctl("clients")["clients"] == initial
    sp.run([root / "key", "alt+shift+right"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"][0]["id"] == other["id"])
    swapped = ctl("clients")["clients"]
    assert swapped[1]["geometry"] == other["geometry"], swapped
    sp.run([root / "key", "alt+shift+left"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)
    config.write_text('[bindings]\n"Alt+j"="swap-right"\n"Super+Left"="focus-left"\n')
    assert ctl("reload")["changed"]
    config.write_text('[bindings]\n"super+LEFT"="focus-left"\n"ALT+J"="swap-right"\n')
    assert not ctl("reload")["changed"]
    sp.run([root / "key", "alt+j"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == swapped)
    sp.run([root / "key", "alt+shift+left"], env=env, check=True, timeout=4)
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == initial)
    config.write_text("")
    assert ctl("reload")["changed"]
    assert ctl("swap", origin["id"], "right")["changed"]
    wait_for(lambda: settled(2) and ctl("clients")["clients"] == swapped)
    assert ctl("focus", origin["id"], "left")["changed"]
    assert ctl("clients")["clients"][0]["focused"]
    children[1].terminate()
    wait_for(lambda: settled(1))
    ctl("focus", origin["id"], "left", error="invalid_target")
    for op, value in (("resize", "left"), ("floating", "on"), ("fullscreen", "toggle")):
        ctl(op, origin["id"], value, error="invalid_target")
    stale = ctl("batch", "gaps", out_id, "off", "floating", origin["id"], "on", error="invalid_target")
    assert stale.get("failed") == 2 and tag_row()["gaps_enabled"] is True, stale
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
    config = root / ".config/dwl/config.toml"
    config.parent.mkdir(parents=True)
    config.write_text("[gaps]\nouter = 42\ninner = -1\n")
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
