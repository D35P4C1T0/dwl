# Virtual pointer + virtual keyboard drag client

Small standalone Wayland client (`vptr-drag.c`) that combines `zwp_virtual_keyboard_v1` and `zwlr_virtual_pointer_v1` to perform one modifier-held left or right button drag between absolute coordinates in `1280x720` (configurable via `--extent`).

## Protocol provenance

- `protocols/wlr-virtual-pointer-unstable-v1.xml` is copied verbatim from pinned wlroots `0.21.0-dev` commit `9c05a3a16c4d7fcd96845a0d396320e13e1f2c77` (`protocol/wlr-virtual-pointer-unstable-v1.xml`, SHA-256 `3ff6d540be0bc5228195bf072bde42117ea17945a5c2061add5d3cf97d6bb524`), preserving Josef Gajdusek's MIT/Expat copyright notice.
- Also uses `protocols/virtual-keyboard-unstable-v1.xml` (already vendored from the same pinned wlroots revision).

## Socket safety

`vptr-drag` never reads ambient `WAYLAND_DISPLAY`, `WAYLAND_SOCKET`, or `XDG_RUNTIME_DIR`. It requires `--socket /abs/path/to/private/dir/wayland-N` and rejects:
- Relative paths or non-socket paths.
- Host session directories under `/run/user/`.
- Directories not owned by the current user or not mode `0700`.

## Build

Requires `cc`, `pkg-config`, `wayland-scanner`, `wayland-client`, and `xkbcommon` (already required to build `dwl`). Build into a private temporary directory:

```sh
dir=$(mktemp -d)
scanner=$(pkg-config --variable=wayland_scanner wayland-scanner)

"$scanner" client-header protocols/virtual-keyboard-unstable-v1.xml \
    "$dir/virtual-keyboard-unstable-v1-client-protocol.h"
"$scanner" private-code protocols/virtual-keyboard-unstable-v1.xml \
    "$dir/virtual-keyboard-unstable-v1-client-protocol.c"
"$scanner" client-header protocols/wlr-virtual-pointer-unstable-v1.xml \
    "$dir/wlr-virtual-pointer-unstable-v1-client-protocol.h"
"$scanner" private-code protocols/wlr-virtual-pointer-unstable-v1.xml \
    "$dir/wlr-virtual-pointer-unstable-v1-client-protocol.c"

cc -O1 -g -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
    -Wno-unused-parameter -Wshadow -Werror=strict-prototypes -Werror=implicit \
    -Werror=return-type -Werror=incompatible-pointer-types \
    -I"$dir" $(pkg-config --cflags wayland-client xkbcommon) \
    tests/pointer/vptr-drag.c \
    "$dir/virtual-keyboard-unstable-v1-client-protocol.c" \
    "$dir/wlr-virtual-pointer-unstable-v1-client-protocol.c" \
    $(pkg-config --libs wayland-client xkbcommon) \
    -o "$dir/vptr-drag"
```

## Run against a private headless compositor

```sh
run=$(mktemp -d)
chmod 0700 "$run"

env -i PATH="$PATH" HOME="$run" XDG_RUNTIME_DIR="$run" \
    WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
    WLR_LIBINPUT_NO_DEVICES=1 XKB_DEFAULT_LAYOUT=us \
    ./dwl >/dev/null 2>&1 &
dpid=$!

# Wait for $run/wayland-0, then run an Alt+Ctrl+left or Alt+Ctrl+right drag:
"$dir/vptr-drag" --socket "$run/wayland-0" --button left --from 320,360 --to 960,360
"$dir/vptr-drag" --socket "$run/wayland-0" --button right --from 704,360 --to 864,360

kill -TERM "$dpid" && wait "$dpid"
rm -rf "$run" "$dir"
```

Options:
- `--socket PATH` (required): Absolute path to the private mode-`0700` Wayland test socket.
- `--button left|right` (required): Pointer button (`BTN_LEFT` or `BTN_RIGHT`).
- `--from X0,Y0` / `--to X1,Y1` (required): Start and end absolute coordinates inside `--extent`.
- `--mods SPEC`: `+`-separated modifiers (`alt`, `ctrl`, `shift`, `super`/`logo`) or `none`; default `alt+ctrl`.
- `--extent WxH`: Absolute coordinate frame; default `1280x720`.
- `--steps N`: Motion interpolation steps from start to end; default `4`.
- `--timeout-ms MS`: Per-roundtrip timeout in milliseconds; default `5000`.

Run `make check-pointer` from the repository root for the integrated headless
test. It requires Python 3, Foot and grim. The helper's `--wait-release`
option prints `VPTR_HELD` after the last motion and waits for a byte on
stdin before releasing. The timeout also applies to this wait.
