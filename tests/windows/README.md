# Headless Window Actions Integration Test (Task B1e)

Standalone private headless Pixman integration test verifying M1 window actions via virtual keyboard input (`tests/input/vkb-send.c`) and Foot clients without touching host sockets or input devices.

## Scenarios Verified

1. **Maximize toggle (`Alt+b`):** focused tiled client switches to `floating=1`, `fullscreen=0`, then restores to `floating=0`.
2. **Minimize & restore (`Alt+z` / `Alt+Shift+z`):** minimizing focuses the remaining visible client; restoring recovers the latest minimized client on the current view.
3. **Hidden client close:** terminating a minimized client while another client is also minimized leaves the compositor responsive and `Alt+Shift+z` skips the exited client to restore the surviving minimized client.
4. **Sticky toggle (`Alt+v`):** a sticky client follows across tag switches (`Alt+2` / `Alt+1`) on the same output while retaining its original tag bit (`sel=1`), and stays on its original tag once unstuck.
5. **Clean shutdown:** closes clients cleanly and requires exit code `0` on `SIGTERM`.

## Usage

```sh
tests/windows/actions.sh /path/to/dwl
```

Requires `foot`, `pkg-config`, `wayland-scanner`, `wayland-client`, `xkbcommon`, and a C compiler. Builds a private temporary copy of `tests/input/vkb-send.c` with `z`, `v`, and `b` injected into `key_table[]` if absent.
