# Headless smoke test harness

Isolated headless Pixman smoke tests for `dwl`.

## Files

- `headless.sh` — Runs a full headless compositor and native client lifecycle against an explicit `dwl` binary path.
- `smoke-client.c` — Minimal native Wayland client (`--now-ms`, `--probe`, `--ping`, `--window`) using `wayland-client` and `xdg-shell`. Compiled privately per run into the run's temporary directory (or supplied via `--client-bin`).
- `verify.sh` — Verification matrix covering a single run, two simultaneous runs, invalid binaries, startup timeout cleanup, `SIGTERM`/`SIGINT` interrupted-run cleanup, and missing-dependency rejection.

## What `headless.sh` checks

1. **Explicit binary & dependency validation** — Refuses to run without an explicit binary path and fails immediately if the binary is missing/non-executable or if any required tool or library is absent. Missing dependencies never count as a pass.
2. **Environment isolation** — Creates a unique mode-`0700` temporary tree (`mktemp -d "${TMPDIR:-/tmp}/dwl-smoke.XXXXXX"`) with private `XDG_RUNTIME_DIR`, `HOME`, `XDG_CONFIG_HOME`, `XDG_CACHE_HOME`, and `XDG_DATA_HOME`. Launches `dwl` and `smoke-client` with `env -i` so host Wayland/X11 sockets, ambient `WLR_*` variables, and user startup/config files are never inherited.
3. **Headless Pixman startup** — Launches `dwl` with `WLR_BACKENDS=headless`, `WLR_RENDERER=pixman`, `WLR_HEADLESS_OUTPUTS=1`, and `WLR_LIBINPUT_NO_DEVICES=1`.
4. **Readiness & globals validation** — Discovers the Wayland socket created inside the private runtime directory, connects via `smoke-client --probe` with bounded timeouts, asserts `1` advertised `wl_output`, and checks required compositor globals:
   - `wl_compositor`
   - `wl_shm`
   - `wl_seat`
   - `wl_output` (exactly 1)
   - `xdg_wm_base`
   - `zwlr_layer_shell_v1`
   - `ext_session_lock_manager_v1`
5. **Native window mapping & status observation** — Maps an SHM `xdg_toplevel` surface with a unique `app_id` and `title`, waits for configure/commit readiness, and asserts that both `appid` and `title` appear in `dwl`'s status output on the headless output.
6. **Clean client close & responsiveness** — Requests clean client exit via `SIGTERM`, confirms `smoke-client` exits `0`, asserts `dwl` emits a cleared `appid` status line afterward, and runs a fresh Wayland roundtrip (`smoke-client --ping`) to verify the compositor remains responsive.
7. **Clean compositor shutdown** — Sends `SIGTERM` to `dwl`, waits within a bounded shutdown timeout, and requires exit code `0`. A watchdog `SIGKILL` counts as a failure.
8. **Cleanup & diagnostics** — Tracks only owned PIDs (using `setsid` process groups when available, with no global process matching). Traps `EXIT`, `INT`, `TERM`, and `HUP` to terminate owned processes and remove the private temporary directory. On failure, prints captured `dwl.stderr`, `dwl.stdout`, probe, client, and build logs before cleaning up.

## Dependencies

All dependencies match what is already required to build `dwl`; no external GUI client (`foot`, `weston-simple-shm`, `wayland-info`) is required.

- Shell and core utilities: `bash`, `env`, `mktemp`, `chmod`, `rm`, `kill`, `grep`, `awk`, `tail`, `sleep` (supporting fractional seconds).
- Optional: `setsid` (used when present so owned process-group teardown also reaps grandchildren spawned by wrapper scripts during timeout/interrupt tests).
- Helper build dependencies (unless `--client-bin` is supplied):
  - C compiler (`${CC:-cc}`)
  - `pkg-config`
  - `wayland-scanner`
  - `wayland-client` (`pkg-config --exists wayland-client`)
  - `wayland-protocols` (`stable/xdg-shell/xdg-shell.xml`)
- For `verify.sh` interrupted-run child inspection: Linux `/proc/<pid>/task/*/children`.

## Usage

Run a single smoke test against a built binary:

```sh
./tests/smoke/headless.sh ./dwl
```

Run with monotonic timing output and verbose wlroots logs on failure:

```sh
./tests/smoke/headless.sh --timing --dwl-debug ./dwl
```

Run the full verification matrix (single, two simultaneous runs, invalid binaries, startup timeout cleanup, `SIGTERM`/`SIGINT` cleanup, and missing-dependency rejection):

```sh
./tests/smoke/verify.sh ./dwl
```

Run `headless.sh` options:

```text
--bin PATH               Explicit path to the dwl binary to test
--client-bin PATH        Optional prebuilt smoke-client binary
--startup-timeout SEC    Max seconds to wait for Wayland readiness (default: 5)
--step-timeout SEC       Max seconds per map/status/close/ping step (default: 5)
--shutdown-timeout SEC   Max seconds to wait for clean SIGTERM exit (default: 5)
--hold-ms MS             Extra milliseconds to hold mapped window before close (default: 0)
--timing                 Print structured monotonic timing metrics (ms) on success
--timing-file PATH       Write structured monotonic timing metrics (ms) to PATH
--keep-logs DIR          Copy captured logs into DIR before cleanup
--dwl-debug              Pass -d to dwl for verbose wlroots debug logs
--quiet                  Suppress informational progress messages
```

## Proposed `make check` recipe

Per C0 write-scope rules, the root `Makefile` is lead-owned and untouched by this card. Below is the proposed minimal addition for L0 integration:

```makefile
SMOKE_FLAGS =

check: dwl
	./tests/smoke/headless.sh $(SMOKE_FLAGS) ./dwl

check-smoke-verify: dwl
	./tests/smoke/verify.sh ./dwl

.PHONY: check check-smoke-verify
```

Notes for integration:
- `check` depends on `dwl` and passes `./dwl` explicitly; it leaves no build artifacts, sockets, or logs inside the repository tree.
- Callers can pass `make check SMOKE_FLAGS="--timing --dwl-debug"` or test an XWayland-enabled build after rebuilding `dwl` with `XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'`.
- If `make check` is later run under ASan/UBSan (`CFLAGS="-fsanitize=address,undefined"`), `headless.sh` forwards `ASAN_OPTIONS`, `UBSAN_OPTIONS`, `LSAN_OPTIONS`, and `LD_LIBRARY_PATH` when set.

## Initial timing method

Pass `--timing` or `--timing-file <path>` to `headless.sh` to emit monotonic millisecond timings measured via `clock_gettime(CLOCK_MONOTONIC)` inside `smoke-client --now-ms`. Helper client compilation occurs before `T_START`, so compilation overhead is excluded from the reported numbers.

Reported fields:

- `startup_ready_ms` — Compositor launch to successful Wayland socket connect + globals probe roundtrip.
- `client_map_ms` — Readiness to native `xdg_toplevel` configure, SHM commit, and post-commit roundtrip.
- `status_observe_ms` — Readiness to observing the client's `app_id` and `title` in `dwl` status output.
- `client_close_ms` — `SIGTERM` to `smoke-client` until clean client exit and cleared `appid` status line.
- `post_close_ping_ms` — Fresh Wayland connection + roundtrip after client teardown.
- `shutdown_ms` — `SIGTERM` to `dwl` until clean exit (`0`).
- `total_ms` — End-to-end headless lifecycle time (excluding any `--hold-ms` delay).

Example multi-sample collection (keeping raw samples in a private temp directory):

```sh
samples=$(mktemp -d)
for i in 1 2 3 4 5; do
    ./tests/smoke/headless.sh --quiet --timing-file "$samples/run-$i.txt" ./dwl
done
grep -h '^total_ms=' "$samples"/run-*.txt
rm -rf "$samples"
```

### Timing scope and limitations

- Measurements reflect headless Pixman software lifecycle timing and polling granularity (~20ms shell poll interval for file/status checks), not physical DRM scanout, input-to-photon latency, or GPU frame pacing.
- CI integration, XWayland runtime checks, nested Wayland sessions, and comparative MangoWM benchmarks are intentionally deferred to follow-up cards (C1 and later).
