# Local repeatable build matrix

Self-contained local CI entry point that exports a specified committed Git revision into a private mode-`0700` temporary workspace and runs all four build/test lanes from clean unpacked sources.

## Files

- `ci.sh` — Single local CI entry script (`tests/matrix/ci.sh [OPTIONS] [REV]`).
- `README.md` — Lane overview, dependencies, sanitizer leak policy, and reproduction commands.

## Lanes

Each lane runs from its own fresh unpack of `git archive <REV>` under `timeout -k 5 <lane-timeout>` with ambient host display variables (`DISPLAY`, `WAYLAND_DISPLAY`, `WAYLAND_SOCKET`, `XAUTHORITY`) unset and `TMPDIR` confined inside the private matrix workspace:

1. **`native`** — Clean `make`, verifies `libwlroots-0.21` linkage via `ldd`, runs `make check check-input check-focus`, and runs `make check-smoke-verify` once (harness verification matrix).
2. **`xwayland`** — Clean `make XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'`, verifies `libwlroots-0.21` and `libxcb-icccm` linkage, runs `make check`, and runs the real headless X11 client test (`tests/integration/clients.sh x11 ./dwl`).
3. **`sanitizer`** — Clean ASan + UBSan build (`CFLAGS='-O1 -fsanitize=address,undefined -fno-omit-frame-pointer' LDFLAGS='-fsanitize=address,undefined'`), verifies `libwlroots-0.21` and `libasan` linkage, and runs `make check check-focus` under the explicit leak policy.
4. **`dist`** — Runs `make dist`, verifies a single `dwl-*.tar.gz` archive is produced, unpacks it into a fresh directory, builds `dwl`, verifies `libwlroots-0.21` linkage, and runs `make check`.

## Sanitizer leak policy

`ci.sh` always enforces an explicit ASan/LSan leak policy and prints the active setting at startup:

- **`--leak-policy strict` (default)**: `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=0` and `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. Verified locally to run LeakSanitizer at `dwl` shutdown and pass with zero leaks on headless `make check`.
- **`--leak-policy off`**: `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:abort_on_error=0` (with UBSan still halting on error). Use only in environments where LSan ptrace attachment is unavailable (for example, restricted containers without `CAP_SYS_PTRACE`). Disabled leak detection is never silent.

## Dependencies

The focus probes require Python 3 and the xdg-dialog-v1 and ext-session-lock-v1 XML files from wayland-protocols. The other build prerequisites are listed below.

- Tools: `git`, `make`, `tar`, `ldd`, `timeout`, `awk`, `tail`, `grep`, `mktemp`, `chmod`, `rm`, `bash`, `${CC:-cc}`, `pkg-config`, `wayland-scanner`, `wayland-info`, `Xwayland`, `xmessage`.
- `pkg-config`: `wlroots-0.21` (checked in `$HOME/.local/opt/wlroots-0.21/lib/pkgconfig` and system paths), `wayland-server`, `wayland-client`, `wayland-protocols`, `xkbcommon`, `libinput`, `xcb`, `xcb-icccm`.
- No package installation, network access, or hosted CI workflow changes are performed.

## Usage

Run the full matrix against `HEAD` (or any committed SHA/branch):

```sh
./tests/matrix/ci.sh HEAD
```

Useful options:

```text
--repo PATH              Git repository path (default: repository root)
--jobs N                 Parallel make jobs (default: 4)
--lane-timeout SEC       Per-lane runtime bound in seconds (default: 120)
--leak-policy strict|off ASan leak check policy (default: strict)
--keep-logs DIR          Copy lane logs into DIR before removing private temp dir
```

## Failure diagnostics and cleanup

On any lane failure, timeout, or signal (`INT`, `TERM`, `HUP`), `ci.sh` prints the failing lane status and the last 60 lines of that lane's log, terminates any active lane process, optionally copies logs to `--keep-logs`, and removes the entire private temporary workspace (including all nested test temp directories).

Demonstrating an intentional failure against an isolated throwaway clone (without modifying the working repo):

```sh
# 1. Missing required tool fails fast with clear error:
env -i PATH="/nonexistent" /bin/bash ./tests/matrix/ci.sh HEAD

# 2. Invalid revision fails fast before creating any workspace:
./tests/matrix/ci.sh nonexistent-rev

# 3. Tight timeout fails cleanly and leaves TMPDIR empty:
t=$(mktemp -d)
TMPDIR="$t" ./tests/matrix/ci.sh --lane-timeout 1 HEAD || true
ls -A "$t"   # empty
rmdir "$t"
```

## Scope boundaries

- Local repeatable CI entry only; hosted CI workflows, nested Wayland sessions, physical DRM/VRR testing, and comparative benchmarks remain out of scope for C1.
