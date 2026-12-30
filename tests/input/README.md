# Headless virtual keyboard integration tests

Repeatable headless Pixman input tests using `zwp_virtual_keyboard_manager_v1` inside a private Wayland runtime directory. No host sockets, host input devices, or user XKB configuration are touched.

## Files

- `vkb.sh` — Test driver accepting an explicit `dwl` binary path, launching headless Pixman (`WLR_BACKENDS=headless`, `WLR_RENDERER=pixman`, `WLR_HEADLESS_OUTPUTS=1`, `XKB_DEFAULT_LAYOUT=us`), running key sequences, verifying `dwl` status transitions, and requiring clean `SIGTERM` shutdown (`exit 0`).
- `vkb-send.c` — Minimal Wayland virtual keyboard helper compiled privately into the run's temporary directory from `protocols/virtual-keyboard-unstable-v1.xml`.

## Protocol provenance

`protocols/virtual-keyboard-unstable-v1.xml` is copied verbatim from the pinned wlroots 0.21.0-dev revision (`9c05a3a16c4d7fcd96845a0d396320e13e1f2c77`, `protocol/virtual-keyboard-unstable-v1.xml`, SHA-256 `b4898f92c27db08c75bb82e9eeec5b179b80a4d6aeb34c26da60b485fca9c450`) with its original MIT/Expat copyright notice preserved.

## Checks

1. **Stock view selection (default)** — Sends `Alt+2`, `Alt+Ctrl+3`, `Alt+0`, `Alt+Tab`, `Alt+Tab`, `Alt+1` and asserts resulting selected tag masks `2,6,511,6,511,1` on the headless output.
2. **Per-tag layout profiles (`--profiles`, optional)** — Continuing from tag 1, sends `Alt+m` (expects `[M]`), `Alt+2` (expects `[]=` on tag 2), `Alt+1` (expects `[M]` remembered on tag 1), and `Alt+t` (expects `[]=` reset). Included in the native build matrix.

## Dependencies

Same dependencies already required to build `dwl`:
- `bash`, `env`, `mktemp`, `chmod`, `rm`, `kill`, `awk`, `tail`, `sleep` (optional `setsid` for owned process-group cleanup)
- `${CC:-cc}`, `pkg-config`, `wayland-scanner`, `wayland-client`, `xkbcommon`
- `protocols/virtual-keyboard-unstable-v1.xml`

## Usage

```sh
# Stock baseline view-selection check:
./tests/input/vkb.sh ./dwl

# Including per-tag layout profiles check (for L1b integration):
./tests/input/vkb.sh --profiles ./dwl
```

Run `make check-input` to test both sequences with the default nine-tag bindings.

## Backend device profiles

`make check-input` also builds `keyboards.c` against the compositor in
a temporary directory. It uses an in-process Wayland display and synthetic
wlroots keyboards, with the US and German layouts from xkeyboard-config.
A deliberately unavailable layout exercises rollback. The separate
`make check-unit` target runs `test_profiles.c` with fake libinput devices.
