# Two-output 31-tag M1 exit test

Repeatable private headless integration test implementing the `PLAN.md` M1 exit scenario without modifying repository files or any local `config.h`.

## Files

- `m1-exit.sh` — Builds a temporary private 31-tag `dwl` (`TAGCOUNT=31`, `XKB_KEY_9` bound to tag index `30` / mask `1073741824`), runs headless Pixman with two virtual outputs (`WLR_HEADLESS_OUTPUTS=2`), drives virtual keyboard and native SHM clients, and asserts clean `SIGTERM` shutdown (`exit 0`).

## What it verifies

1. **Two independent outputs** (`HEADLESS-1` and `HEADLESS-2`) navigated via `Alt+.` and `Alt+,`.
2. **31-tag masks** — single tag 31 (`1073741824`), combined views (`2|tag31 = 1073741826`, `1|tag31 = 1073741825`), all-31 tags (`2147483647`), and repeated `Alt+Tab` previous-view toggles on both outputs.
3. **Independent per-output and per-tag state** — distinct layouts (`[]=`, `[M]`, `><>`) and independent `Alt+Tab` history per output.
4. **Focus recovery after hidden client exit** — maps two native Wayland clients (`m1-live-a`, `m1-close-b`) on output 1 tag 31 (`[M]` -> `[1]` -> `[2]`), switches to tag 2 (`[]=`), closes the focused hidden client `m1-close-b`, returns via `Alt+Tab`, and verifies tag 31 retains monocle (`[1]`) and focus resolves to surviving client `m1-live-a` while other tags and output 2 keep their settings.
5. **Cross-output scratchpad and fullscreen refusal (`--scratch`, optional)** — uses real `foot` via a private wrapper running `sleep` and counting launches (no interactive shell). Verifies `Alt+s` is refused while fullscreen (`Alt+e`), shows the centered floating scratchpad (`dwl-scratch`, `floating 1`) on `MON1`, hides restoring `MON1` focus, recalls the same single instance on `MON2` after `Alt+period` without duplicate launch, hides restoring `MON2` focus, and refuses recall over `MON2` fullscreen.

## Dependencies

Same dependencies already required to build `dwl` and `tests/input/vkb.sh`:
- `bash`, `env`, `make`, `mktemp`, `chmod`, `rm`, `cp`, `kill`, `awk`, `tail`, `grep`, `sleep` (optional `setsid`)
- `${CC:-cc}`, `pkg-config`, `wayland-scanner`, `wlroots-0.21`, `wayland-server`, `wayland-client`, `wayland-protocols`, `xkbcommon`, `libinput`
- Reuses `tests/input/vkb-send.c` and `tests/smoke/smoke-client.c`.
- Optional `--scratch` flag also requires `foot`, `wc`, Python 3 and `grim` to check the centered border and equal dimensions on both outputs.

## Usage

```sh
./tests/outputs/m1-exit.sh

# Include cross-output scratchpad & fullscreen refusal (Foot, grim and Python 3)
./tests/outputs/m1-exit.sh --scratch

# With sanitizers on the temporary 31-tag dwl build:
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=0 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
./tests/outputs/m1-exit.sh \
    --cflags '-O1 -fsanitize=address,undefined -fno-omit-frame-pointer' \
    --ldflags '-fsanitize=address,undefined'
```
