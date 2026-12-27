#!/usr/bin/env python3
"""Headless terminal-swallowing test using two native Foot clients and grim."""
import argparse
import os
import shutil
import subprocess as sp
import sys
import tempfile
import time
from pathlib import Path

CHILD_RGB = bytes.fromhex("301020")
ROOT_RGB = bytes((0x22, 0x22, 0x22))
FOCUS_RGB = bytes((0x00, 0x55, 0x77))

OUTER_SCRIPT = """
import pathlib, subprocess as sp, sys, time
root = pathlib.Path(sys.argv[1])
def wait(name):
    while not (root / name).exists():
        time.sleep(0.02)
wait("spawn")
child = sp.Popen(["foot", "-c", "/dev/null", "--app-id", "swallow-child",
                  "-o", "colors-dark.background=301020", "sleep", "30"], stderr=sp.DEVNULL)
try:
    wait("stop_child")
finally:
    child.terminate()
    try:
        child.wait(timeout=3)
    except sp.TimeoutExpired:
        child.kill()
        child.wait()
wait("ping")
sys.stdout.write("\\x1b]2;foot-usable\\x07")
sys.stdout.flush()
(root / "pong").write_text("ok\\n")
wait("stop_outer")
"""


def wait_for(predicate, label, timeout=5.0, proc=None):
    deadline = time.monotonic() + timeout
    while not predicate():
        if proc and proc.poll() is not None:
            raise RuntimeError(f"dwl exited early ({proc.returncode}) waiting for {label}")
        if time.monotonic() > deadline:
            raise RuntimeError(f"timed out waiting for {label}")
        time.sleep(0.03)


def latest_field(status_path, field):
    val = None
    for line in status_path.read_text(errors="replace").splitlines():
        parts = line.split(" ", 2)
        if len(parts) >= 2 and parts[1] == field:
            val = parts[2] if len(parts) == 3 else ""
    return val


def capture_ppm(env):
    ppm = sp.check_output(["grim", "-t", "ppm", "-"], env=env, timeout=4)
    magic, size, depth, pixels = ppm.split(b"\n", 3)
    w, h = map(int, size.decode().split())
    if (magic, depth) != (b"P6", b"255") or len(pixels) != w * h * 3 or w < 320 or h < 200:
        raise RuntimeError(f"unexpected PPM: {magic!r} {size!r} {depth!r}")
    return w, h, pixels


def row_px(w, pixels, y):
    row = pixels[y * w * 3:(y + 1) * w * 3]
    return [row[x:x + 3] for x in range(0, len(row), 3)]


def fills_output(env, child=False):
    w, h, pixels = capture_ppm(env)
    mid, bot, top = row_px(w, pixels, h // 2), row_px(w, pixels, h - 1), row_px(w, pixels, 0)
    return (len(set(mid)) == 1 and mid[0] != ROOT_RGB and (mid[0] == CHILD_RGB) == child
            and len(set(bot)) == 1 and bot[0] == mid[0]
            and top[w - 1] == mid[0])


def shows_two_tiles(env):
    w, h, pixels = capture_ppm(env)
    row = row_px(w, pixels, h // 2)
    return (row[0] == ROOT_RGB and row[8] == FOCUS_RGB
            and row[w // 4] == CHILD_RGB
            and row[3 * w // 4] not in (ROOT_RGB, FOCUS_RGB)
            and len(set(row)) >= 4)


def stop_proc(proc):
    if proc is None or proc.poll() is not None:
        return
    proc.terminate()
    try:
        proc.wait(timeout=4)
    except sp.TimeoutExpired:
        proc.kill()
        proc.wait()


def run_test(dwl_bin, disabled):
    for tool in ("foot", "grim"):
        if not shutil.which(tool):
            raise RuntimeError(f"missing required tool: {tool}")
    if not (dwl_bin.is_file() and os.access(dwl_bin, os.X_OK)):
        raise RuntimeError(f"dwl binary not executable: {dwl_bin}")

    with tempfile.TemporaryDirectory(prefix="dwl-swallow-", dir="/tmp") as tmp:
        root = Path(tmp)
        status, stderr_log, outer_py = root / "status", root / "dwl.stderr", root / "outer.py"
        outer_py.write_text(OUTER_SCRIPT)
        env = {
            "PATH": os.environ["PATH"], "HOME": tmp, "XDG_RUNTIME_DIR": tmp,
            "WLR_BACKENDS": "headless", "WLR_RENDERER": "pixman",
            "WLR_HEADLESS_OUTPUTS": "1", "WLR_LIBINPUT_NO_DEVICES": "1",
        }
        for key in ("LD_LIBRARY_PATH", "ASAN_OPTIONS", "UBSAN_OPTIONS", "LSAN_OPTIONS"):
            if key in os.environ:
                env[key] = os.environ[key]

        outer = server = None
        try:
            with status.open("w") as out_f, stderr_log.open("w") as err_f:
                server = sp.Popen([str(dwl_bin)], env=env, stdout=out_f, stderr=err_f)
            socket = root / "wayland-0"
            wait_for(socket.is_socket, "wayland socket", proc=server)
            env["WAYLAND_DISPLAY"] = socket.name

            outer = sp.Popen(["foot", "-c", "/dev/null", "--app-id", "foot",
                              sys.executable, str(outer_py), tmp],
                             env=env, stderr=sp.DEVNULL)
            wait_for(lambda: latest_field(status, "appid") == "foot", "outer foot map", proc=server)
            wait_for(lambda: fills_output(env), "outer foot full output", proc=server)

            (root / "spawn").write_text("go\n")
            wait_for(lambda: latest_field(status, "appid") == "swallow-child",
                     "swallow-child map", proc=server)
            if disabled:
                wait_for(lambda: shows_two_tiles(env), "two tiles (--disabled)", proc=server)
            else:
                wait_for(lambda: fills_output(env, child=True),
                         "swallow-child fills output (smart borders)", proc=server)

            (root / "stop_child").write_text("stop\n")
            wait_for(lambda: latest_field(status, "appid") == "foot",
                     "outer foot focus return", proc=server)
            wait_for(lambda: fills_output(env), "outer foot restores full output", proc=server)

            (root / "ping").write_text("ping\n")
            wait_for(lambda: (root / "pong").exists()
                     and latest_field(status, "title") == "foot-usable",
                     "outer foot remains usable", proc=server)

            (root / "stop_outer").write_text("stop\n")
            outer.wait(timeout=4)
            wait_for(lambda: latest_field(status, "appid") == "", "empty view on exit", proc=server)

            server.terminate()
            if server.wait(timeout=4) != 0:
                raise RuntimeError(f"dwl exited with status {server.returncode}")
        finally:
            stop_proc(outer)
            stop_proc(server)

    mode = "disabled (two tiles)" if disabled else "swallow enabled (single full tile)"
    print(f"[swallow] PASS: {mode}, terminal returned and stayed usable")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="Headless terminal swallowing test")
    ap.add_argument("--disabled", action="store_true", help="Verify default two-tile layout")
    ap.add_argument("binary", type=Path, help="Explicit path to dwl binary")
    ns = ap.parse_args()
    run_test(ns.binary.resolve(), ns.disabled)
