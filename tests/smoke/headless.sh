#!/usr/bin/env bash
# Isolated headless Pixman smoke test harness for dwl.
#
# Runs a complete client lifecycle against an explicit dwl binary:
#   1. Starts dwl with WLR_BACKENDS=headless, WLR_RENDERER=pixman,
#      WLR_HEADLESS_OUTPUTS=1 in a private mode-0700 runtime directory.
#   2. Detects readiness by connecting to the new Wayland socket and validates
#      expected Wayland globals and virtual output count.
#   3. Maps a native Wayland xdg_toplevel window with a unique app_id.
#   4. Observes the app_id and title in dwl's status output.
#   5. Closes the client, confirms status clears, and verifies responsiveness
#      with a fresh Wayland roundtrip.
#   6. Requests clean shutdown via SIGTERM and asserts exit status 0 within a
#      bounded timeout (watchdog kill counts as failure).

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
CLIENT_SRC="$SCRIPT_DIR/smoke-client.c"

DWL_BIN=""
CLIENT_BIN=""
STARTUP_TIMEOUT="5"
STEP_TIMEOUT="5"
SHUTDOWN_TIMEOUT="5"
HOLD_MS="0"
TIMING_STDOUT=0
TIMING_FILE=""
KEEP_LOGS_DIR=""
DWL_DEBUG=0
QUIET=0

WORKDIR=""
RUNDIR=""
HOMEDIR=""
CFGDIR=""
CACHEDIR=""
DATADIR=""
BUILDDIR=""
LOGDIR=""

DWL_PID=""
DWL_HAS_PGID=0
CLIENT_PID=""
CLIENT_HAS_PGID=0
WAYLAND_SOCKET_NAME=""
APP_ID=""
WIN_TITLE=""
OUTPUT_NAME=""
CLEANED_UP=0
HAS_SETSID=0

usage() {
	cat <<'EOF'
Usage: tests/smoke/headless.sh [OPTIONS] <dwl-binary>
       tests/smoke/headless.sh --bin <dwl-binary> [OPTIONS]

Options:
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
  -h, --help               Show this help message
EOF
}

log_info() {
	if [ "$QUIET" -eq 0 ]; then
		printf '[smoke] %s\n' "$*"
	fi
}

log_err() {
	printf '[smoke] ERROR: %s\n' "$*" >&2
}

parse_timeout_ms() {
	local raw="$1"
	local label="$2"
	local ms
	if ! awk -v v="$raw" 'BEGIN { exit !(v ~ /^([0-9]+(\.[0-9]+)?|\.[0-9]+)$/ && (v + 0) > 0) }'; then
		log_err "invalid $label value '$raw' (expected positive number of seconds)"
		exit 2
	fi
	ms=$(awk -v v="$raw" 'BEGIN { printf "%d", int(v * 1000 + 0.5) }')
	if [ "$ms" -le 0 ]; then
		ms=1
	fi
	printf '%s\n' "$ms"
}

parse_nonneg_int() {
	local raw="$1"
	local label="$2"
	case "$raw" in
		''|*[!0-9]*)
			log_err "invalid $label value '$raw' (expected non-negative integer)"
			exit 2
			;;
	esac
	printf '%s\n' "$raw"
}

resolve_path() {
	local p="$1"
	local dir base
	if [ "${p#/}" != "$p" ]; then
		printf '%s\n' "$p"
		return 0
	fi
	dir=$(dirname "$p")
	base=$(basename "$p")
	if [ -d "$dir" ]; then
		printf '%s/%s\n' "$(cd "$dir" && pwd)" "$base"
	else
		printf '%s/%s\n' "$(pwd)" "$p"
	fi
}

now_ms() {
	"$CLIENT_BIN" --now-ms
}

kill_owned_target() {
	local sig="$1"
	local pid="$2"
	local has_pgid="$3"
	if [ "$has_pgid" -eq 1 ]; then
		kill "-$sig" -- "-$pid" 2>/dev/null || kill "-$sig" "$pid" 2>/dev/null || true
	else
		kill "-$sig" "$pid" 2>/dev/null || true
	fi
}

terminate_owned_pid() {
	local pid="$1"
	local has_pgid="$2"
	local label="$3"
	local grace_ms="${4:-2000}"
	local waited=0

	[ -n "$pid" ] || return 0
	if ! kill -0 "$pid" 2>/dev/null; then
		wait "$pid" 2>/dev/null || true
		return 0
	fi

	kill_owned_target TERM "$pid" "$has_pgid"
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$waited" -ge "$grace_ms" ]; then
			printf '[smoke] warning: %s (pid %s) did not exit after SIGTERM; sending SIGKILL\n' \
				"$label" "$pid" >&2
			kill_owned_target KILL "$pid" "$has_pgid"
			break
		fi
		sleep 0.05
		waited=$((waited + 50))
	done
	wait "$pid" 2>/dev/null || true
}

cleanup() {
	if [ "$CLEANED_UP" -eq 1 ]; then
		return
	fi
	CLEANED_UP=1

	if [ -n "$CLIENT_PID" ]; then
		terminate_owned_pid "$CLIENT_PID" "$CLIENT_HAS_PGID" "smoke-client" 1500
		CLIENT_PID=""
	fi
	if [ -n "$DWL_PID" ]; then
		terminate_owned_pid "$DWL_PID" "$DWL_HAS_PGID" "dwl" 2000
		DWL_PID=""
	fi

	if [ -n "$KEEP_LOGS_DIR" ] && [ -n "$LOGDIR" ] && [ -d "$LOGDIR" ]; then
		mkdir -p "$KEEP_LOGS_DIR" 2>/dev/null || true
		cp -f "$LOGDIR"/* "$KEEP_LOGS_DIR"/ 2>/dev/null || true
	fi

	if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
		rm -rf "$WORKDIR"
	fi
}

on_signal() {
	local sig="$1"
	printf '[smoke] interrupted by SIG%s; cleaning up owned processes and %s\n' \
		"$sig" "${WORKDIR:-<none>}" >&2
	cleanup
	trap - INT TERM HUP EXIT
	case "$sig" in
		INT)  exit 130 ;;
		TERM) exit 143 ;;
		HUP)  exit 129 ;;
		*)    exit 1 ;;
	esac
}

trap cleanup EXIT
trap 'on_signal INT' INT
trap 'on_signal TERM' TERM
trap 'on_signal HUP' HUP

dump_file_diag() {
	local label="$1"
	local path="$2"
	local max_lines="${3:-40}"
	if [ -f "$path" ] && [ -s "$path" ]; then
		printf -- '--- %s (last %s lines) ---\n' "$label" "$max_lines" >&2
		tail -n "$max_lines" "$path" >&2
	fi
}

dump_diagnostics() {
	local reason="$1"
	printf '[smoke] FAIL: %s\n' "$reason" >&2
	printf '[smoke] context: bin=%s workdir=%s socket=%s output=%s app_id=%s\n' \
		"${DWL_BIN:-<unset>}" "${WORKDIR:-<unset>}" \
		"${WAYLAND_SOCKET_NAME:-<none>}" "${OUTPUT_NAME:-<none>}" \
		"${APP_ID:-<none>}" >&2
	if [ -n "$LOGDIR" ]; then
		dump_file_diag "dwl.stderr" "$LOGDIR/dwl.stderr" 60
		dump_file_diag "dwl.stdout" "$LOGDIR/dwl.stdout" 40
		dump_file_diag "probe.log" "$LOGDIR/probe.log" 40
		dump_file_diag "client.stderr" "$LOGDIR/client.stderr" 40
		dump_file_diag "client.stdout" "$LOGDIR/client.stdout" 20
		dump_file_diag "ping.log" "$LOGDIR/ping.log" 20
		dump_file_diag "build.log" "$LOGDIR/build.log" 40
	fi
}

fail_smoke() {
	dump_diagnostics "$1"
	exit 1
}

require_cmd() {
	local cmd="$1"
	if ! command -v "$cmd" >/dev/null 2>&1; then
		log_err "missing required command: $cmd"
		exit 1
	fi
}

check_dependencies() {
	local cmd
	for cmd in mktemp chmod rm kill grep awk tail env sleep; do
		require_cmd "$cmd"
	done

	if ! sleep 0.01 2>/dev/null; then
		log_err "sleep does not support fractional seconds"
		exit 1
	fi

	if command -v setsid >/dev/null 2>&1; then
		HAS_SETSID=1
	fi

	if [ -n "$CLIENT_BIN" ]; then
		CLIENT_BIN=$(resolve_path "$CLIENT_BIN")
		if [ ! -f "$CLIENT_BIN" ] || [ ! -x "$CLIENT_BIN" ]; then
			log_err "specified --client-bin is not an executable file: $CLIENT_BIN"
			exit 1
		fi
		return 0
	fi

	if [ ! -r "$CLIENT_SRC" ]; then
		log_err "missing smoke client source file: $CLIENT_SRC"
		exit 1
	fi

	local cc_bin="${CC:-cc}"
	require_cmd "$cc_bin"
	require_cmd pkg-config

	local scanner=""
	scanner=$(pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || true)
	if [ -z "$scanner" ]; then
		scanner=$(command -v wayland-scanner 2>/dev/null || true)
	fi
	if [ -z "$scanner" ] || [ ! -x "$scanner" ]; then
		log_err "missing required dependency: wayland-scanner"
		exit 1
	fi

	if ! pkg-config --exists wayland-client; then
		log_err "missing required pkg-config dependency: wayland-client"
		exit 1
	fi
	if ! pkg-config --exists wayland-protocols; then
		log_err "missing required pkg-config dependency: wayland-protocols"
		exit 1
	fi

	local proto_dir
	proto_dir=$(pkg-config --variable=pkgdatadir wayland-protocols)
	if [ ! -r "$proto_dir/stable/xdg-shell/xdg-shell.xml" ]; then
		log_err "missing xdg-shell protocol XML at $proto_dir/stable/xdg-shell/xdg-shell.xml"
		exit 1
	fi
}

build_smoke_client() {
	local cc_bin="${CC:-cc}"
	local scanner proto_dir xdg_xml
	local wl_cflags wl_libs

	scanner=$(pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || command -v wayland-scanner)
	proto_dir=$(pkg-config --variable=pkgdatadir wayland-protocols)
	xdg_xml="$proto_dir/stable/xdg-shell/xdg-shell.xml"
	wl_cflags=$(pkg-config --cflags wayland-client)
	wl_libs=$(pkg-config --libs wayland-client)

	if ! "$scanner" client-header "$xdg_xml" "$BUILDDIR/xdg-shell-client-protocol.h" \
			>"$LOGDIR/build.log" 2>&1; then
		fail_smoke "wayland-scanner failed generating xdg-shell client header"
	fi
	if ! "$scanner" private-code "$xdg_xml" "$BUILDDIR/xdg-shell-client-protocol.c" \
			>>"$LOGDIR/build.log" 2>&1; then
		fail_smoke "wayland-scanner failed generating xdg-shell client code"
	fi

	# shellcheck disable=SC2086
	if ! "$cc_bin" -O1 -g -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow \
			-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
			-Werror=incompatible-pointer-types \
			-I"$BUILDDIR" $wl_cflags \
			"$CLIENT_SRC" "$BUILDDIR/xdg-shell-client-protocol.c" \
			$wl_libs -o "$BUILDDIR/smoke-client" >>"$LOGDIR/build.log" 2>&1; then
		fail_smoke "failed to compile smoke-client"
	fi

	CLIENT_BIN="$BUILDDIR/smoke-client"
}

build_clean_env_args() {
	CLEAN_ENV_ARGS=(
		"PATH=$PATH"
		"HOME=$HOMEDIR"
		"XDG_RUNTIME_DIR=$RUNDIR"
		"XDG_CONFIG_HOME=$CFGDIR"
		"XDG_CACHE_HOME=$CACHEDIR"
		"XDG_DATA_HOME=$DATADIR"
	)
	if [ -n "${LD_LIBRARY_PATH:-}" ]; then
		CLEAN_ENV_ARGS+=("LD_LIBRARY_PATH=$LD_LIBRARY_PATH")
	fi
	if [ -n "${ASAN_OPTIONS:-}" ]; then
		CLEAN_ENV_ARGS+=("ASAN_OPTIONS=$ASAN_OPTIONS")
	fi
	if [ -n "${UBSAN_OPTIONS:-}" ]; then
		CLEAN_ENV_ARGS+=("UBSAN_OPTIONS=$UBSAN_OPTIONS")
	fi
	if [ -n "${LSAN_OPTIONS:-}" ]; then
		CLEAN_ENV_ARGS+=("LSAN_OPTIONS=$LSAN_OPTIONS")
	fi
}

find_wayland_socket() {
	local cand
	for cand in "$RUNDIR"/wayland-*; do
		[ -e "$cand" ] || continue
		case "$cand" in
			*.lock) continue ;;
		esac
		if [ -S "$cand" ]; then
			basename "$cand"
			return 0
		fi
	done
	return 1
}

# --- Argument parsing ---
while [ $# -gt 0 ]; do
	case "$1" in
		--bin)
			[ $# -ge 2 ] || { log_err "--bin requires a path"; usage >&2; exit 2; }
			DWL_BIN="$2"
			shift 2
			;;
		--client-bin)
			[ $# -ge 2 ] || { log_err "--client-bin requires a path"; usage >&2; exit 2; }
			CLIENT_BIN="$2"
			shift 2
			;;
		--startup-timeout)
			[ $# -ge 2 ] || { log_err "--startup-timeout requires seconds"; usage >&2; exit 2; }
			STARTUP_TIMEOUT="$2"
			shift 2
			;;
		--step-timeout)
			[ $# -ge 2 ] || { log_err "--step-timeout requires seconds"; usage >&2; exit 2; }
			STEP_TIMEOUT="$2"
			shift 2
			;;
		--shutdown-timeout)
			[ $# -ge 2 ] || { log_err "--shutdown-timeout requires seconds"; usage >&2; exit 2; }
			SHUTDOWN_TIMEOUT="$2"
			shift 2
			;;
		--hold-ms)
			[ $# -ge 2 ] || { log_err "--hold-ms requires milliseconds"; usage >&2; exit 2; }
			HOLD_MS="$2"
			shift 2
			;;
		--timing)
			TIMING_STDOUT=1
			shift
			;;
		--timing-file)
			[ $# -ge 2 ] || { log_err "--timing-file requires a path"; usage >&2; exit 2; }
			TIMING_FILE="$2"
			shift 2
			;;
		--keep-logs)
			[ $# -ge 2 ] || { log_err "--keep-logs requires a directory"; usage >&2; exit 2; }
			KEEP_LOGS_DIR="$2"
			shift 2
			;;
		--dwl-debug)
			DWL_DEBUG=1
			shift
			;;
		--quiet)
			QUIET=1
			shift
			;;
		-h|--help)
			usage
			exit 0
			;;
		--)
			shift
			break
			;;
		-*)
			log_err "unknown option: $1"
			usage >&2
			exit 2
			;;
		*)
			if [ -n "$DWL_BIN" ]; then
				log_err "unexpected extra positional argument: $1"
				usage >&2
				exit 2
			fi
			DWL_BIN="$1"
			shift
			;;
	esac
done

if [ $# -gt 0 ]; then
	if [ -n "$DWL_BIN" ]; then
		log_err "unexpected extra argument: $1"
		usage >&2
		exit 2
	fi
	DWL_BIN="$1"
	shift
fi

if [ -z "$DWL_BIN" ]; then
	log_err "explicit dwl binary path is required"
	usage >&2
	exit 2
fi

DWL_BIN=$(resolve_path "$DWL_BIN")
if [ ! -e "$DWL_BIN" ]; then
	log_err "dwl binary does not exist: $DWL_BIN"
	exit 1
fi
if [ ! -f "$DWL_BIN" ]; then
	log_err "dwl binary path is not a regular file: $DWL_BIN"
	exit 1
fi
if [ ! -x "$DWL_BIN" ]; then
	log_err "dwl binary is not executable: $DWL_BIN"
	exit 1
fi

STARTUP_TIMEOUT_MS=$(parse_timeout_ms "$STARTUP_TIMEOUT" "--startup-timeout")
STEP_TIMEOUT_MS=$(parse_timeout_ms "$STEP_TIMEOUT" "--step-timeout")
SHUTDOWN_TIMEOUT_MS=$(parse_timeout_ms "$SHUTDOWN_TIMEOUT" "--shutdown-timeout")
HOLD_MS=$(parse_nonneg_int "$HOLD_MS" "--hold-ms")

check_dependencies

# --- Create isolated private workspace ---
WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/dwl-smoke.XXXXXX")
chmod 0700 "$WORKDIR"
RUNDIR="$WORKDIR/run"
HOMEDIR="$WORKDIR/home"
CFGDIR="$WORKDIR/config"
CACHEDIR="$WORKDIR/cache"
DATADIR="$WORKDIR/data"
BUILDDIR="$WORKDIR/build"
LOGDIR="$WORKDIR/logs"
mkdir -m 0700 "$RUNDIR" "$HOMEDIR" "$CFGDIR" "$CACHEDIR" "$DATADIR" "$BUILDDIR" "$LOGDIR"

if [ -z "$CLIENT_BIN" ]; then
	build_smoke_client
fi

build_clean_env_args

# --- Phase 1: Launch dwl in headless Pixman mode ---
DWL_CMD=("$DWL_BIN")
if [ "$DWL_DEBUG" -eq 1 ]; then
	DWL_CMD+=("-d")
fi

T_START=$(now_ms)

if [ "$HAS_SETSID" -eq 1 ]; then
	env -i "${CLEAN_ENV_ARGS[@]}" \
		WLR_BACKENDS=headless \
		WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=1 \
		WLR_LIBINPUT_NO_DEVICES=1 \
		setsid "${DWL_CMD[@]}" \
		</dev/null >"$LOGDIR/dwl.stdout" 2>"$LOGDIR/dwl.stderr" &
	DWL_PID=$!
	DWL_HAS_PGID=1
else
	env -i "${CLEAN_ENV_ARGS[@]}" \
		WLR_BACKENDS=headless \
		WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=1 \
		WLR_LIBINPUT_NO_DEVICES=1 \
		"${DWL_CMD[@]}" \
		</dev/null >"$LOGDIR/dwl.stdout" 2>"$LOGDIR/dwl.stderr" &
	DWL_PID=$!
	DWL_HAS_PGID=0
fi

# --- Phase 2: Wait for Wayland readiness & validate expected globals ---
STARTUP_DEADLINE=$((T_START + STARTUP_TIMEOUT_MS))
PROBE_READY=0
LAST_PROBE_RC=2

while :; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e
		wait "$DWL_PID"
		dwl_rc=$?
		set -e
		DWL_PID=""
		fail_smoke "compositor exited prematurely during startup (exit code $dwl_rc)"
	fi

	NOW=$(now_ms)
	REM=$((STARTUP_DEADLINE - NOW))
	if [ "$REM" -le 0 ]; then
		break
	fi

	if sock=$(find_wayland_socket); then
		WAYLAND_SOCKET_NAME="$sock"
		probe_slice="$REM"
		if [ "$probe_slice" -gt 250 ]; then
			probe_slice=250
		fi
		set +e
		env -i "${CLEAN_ENV_ARGS[@]}" \
			"WAYLAND_DISPLAY=$WAYLAND_SOCKET_NAME" \
			"$CLIENT_BIN" --probe --timeout-ms "$probe_slice" --expect-outputs 1 \
			>"$LOGDIR/probe.log" 2>&1
		LAST_PROBE_RC=$?
		set -e
		if [ "$LAST_PROBE_RC" -eq 0 ]; then
			PROBE_READY=1
			break
		fi
	fi

	sleep 0.02
done

if [ "$PROBE_READY" -ne 1 ]; then
	if [ -z "$WAYLAND_SOCKET_NAME" ]; then
		fail_smoke "startup timeout (${STARTUP_TIMEOUT}s): compositor did not create a Wayland socket in $RUNDIR"
	elif [ "$LAST_PROBE_RC" -eq 3 ]; then
		fail_smoke "startup readiness failed: connected to $WAYLAND_SOCKET_NAME, but expected globals/outputs check failed"
	else
		fail_smoke "startup timeout (${STARTUP_TIMEOUT}s): failed to complete Wayland readiness probe on $WAYLAND_SOCKET_NAME (rc=$LAST_PROBE_RC)"
	fi
fi

T_READY=$(now_ms)
GLOBALS_SUMMARY=$(awk 'NR == 1 { print; exit }' "$LOGDIR/probe.log")
log_info "ready on $WAYLAND_SOCKET_NAME ($GLOBALS_SUMMARY) in $((T_READY - T_START))ms"

# --- Phase 3: Map a native Wayland test window ---
APP_ID="dwl-smoke-$$-${T_READY}"
WIN_TITLE="dwl-smoke-title-$$"
READY_FILE="$WORKDIR/client.ready"
CLIENT_CEILING_MS=$((STEP_TIMEOUT_MS * 3 + HOLD_MS + 5000))

if [ "$HAS_SETSID" -eq 1 ]; then
	env -i "${CLEAN_ENV_ARGS[@]}" \
		"WAYLAND_DISPLAY=$WAYLAND_SOCKET_NAME" \
		setsid "$CLIENT_BIN" --window \
		--app-id "$APP_ID" \
		--title "$WIN_TITLE" \
		--ready-file "$READY_FILE" \
		--timeout-ms "$CLIENT_CEILING_MS" \
		</dev/null >"$LOGDIR/client.stdout" 2>"$LOGDIR/client.stderr" &
	CLIENT_PID=$!
	CLIENT_HAS_PGID=1
else
	env -i "${CLEAN_ENV_ARGS[@]}" \
		"WAYLAND_DISPLAY=$WAYLAND_SOCKET_NAME" \
		"$CLIENT_BIN" --window \
		--app-id "$APP_ID" \
		--title "$WIN_TITLE" \
		--ready-file "$READY_FILE" \
		--timeout-ms "$CLIENT_CEILING_MS" \
		</dev/null >"$LOGDIR/client.stdout" 2>"$LOGDIR/client.stderr" &
	CLIENT_PID=$!
	CLIENT_HAS_PGID=0
fi

MAP_DEADLINE=$((T_READY + STEP_TIMEOUT_MS))
while [ ! -f "$READY_FILE" ]; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e
		wait "$DWL_PID"
		dwl_rc=$?
		set -e
		DWL_PID=""
		fail_smoke "compositor exited unexpectedly while mapping test window (exit code $dwl_rc)"
	fi
	if ! kill -0 "$CLIENT_PID" 2>/dev/null; then
		set +e
		wait "$CLIENT_PID"
		cli_rc=$?
		set -e
		CLIENT_PID=""
		fail_smoke "test client exited before mapping window (exit code $cli_rc)"
	fi
	if [ "$(now_ms)" -ge "$MAP_DEADLINE" ]; then
		fail_smoke "timed out (${STEP_TIMEOUT}s) waiting for native test window to map"
	fi
	sleep 0.02
done

T_MAPPED=$(now_ms)

# --- Phase 4: Observe app_id and title in dwl status ---
STATUS_DEADLINE=$((T_MAPPED + STEP_TIMEOUT_MS))
MAPPED_APPID_LINE=""

while :; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e
		wait "$DWL_PID"
		dwl_rc=$?
		set -e
		DWL_PID=""
		fail_smoke "compositor exited while waiting for app_id in status (exit code $dwl_rc)"
	fi

	match=$(awk -v id="$APP_ID" '$2 == "appid" && $3 == id { print NR " " $1; found=1; exit } END { if (!found) exit 1 }' \
		"$LOGDIR/dwl.stdout" 2>/dev/null || true)
	if [ -n "$match" ]; then
		MAPPED_APPID_LINE=${match%% *}
		OUTPUT_NAME=${match#* }
		break
	fi

	if [ "$(now_ms)" -ge "$STATUS_DEADLINE" ]; then
		fail_smoke "timed out (${STEP_TIMEOUT}s) waiting for app_id '$APP_ID' in dwl status"
	fi
	sleep 0.02
done

if ! awk -v out="$OUTPUT_NAME" -v title="$WIN_TITLE" \
		'$1 == out && $2 == "title" && $3 == title { found=1; exit } END { exit !found }' \
		"$LOGDIR/dwl.stdout"; then
	fail_smoke "observed app_id '$APP_ID' on $OUTPUT_NAME, but did not observe expected title '$WIN_TITLE' in dwl status"
fi

T_STATUS_SEEN=$(now_ms)
log_info "observed mapped window on $OUTPUT_NAME (app_id=$APP_ID) in $((T_STATUS_SEEN - T_READY))ms"

if [ "$HOLD_MS" -gt 0 ]; then
	HOLD_DEADLINE=$((T_STATUS_SEEN + HOLD_MS))
	while [ "$(now_ms)" -lt "$HOLD_DEADLINE" ]; do
		if ! kill -0 "$DWL_PID" 2>/dev/null; then
			fail_smoke "compositor exited unexpectedly during mapped hold window"
		fi
		if ! kill -0 "$CLIENT_PID" 2>/dev/null; then
			fail_smoke "test client exited unexpectedly during mapped hold window"
		fi
		sleep 0.05
	done
fi

# --- Phase 5: Close client, verify status clears, and verify responsiveness ---
T_CLOSE_START=$(now_ms)
kill -TERM "$CLIENT_PID" 2>/dev/null || true
CLOSE_DEADLINE=$((T_CLOSE_START + STEP_TIMEOUT_MS))
while kill -0 "$CLIENT_PID" 2>/dev/null; do
	if [ "$(now_ms)" -ge "$CLOSE_DEADLINE" ]; then
		fail_smoke "timed out (${STEP_TIMEOUT}s) waiting for test client to close cleanly"
	fi
	sleep 0.02
done

set +e
wait "$CLIENT_PID"
CLI_RC=$?
set -e
CLIENT_PID=""
if [ "$CLI_RC" -ne 0 ]; then
	fail_smoke "test client exited with non-zero status ($CLI_RC) on close"
fi

UNMAP_DEADLINE=$(($(now_ms) + STEP_TIMEOUT_MS))
UNMAP_OBSERVED=0
while :; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e
		wait "$DWL_PID"
		dwl_rc=$?
		set -e
		DWL_PID=""
		fail_smoke "compositor exited unexpectedly after client closed (exit code $dwl_rc)"
	fi

	if tail -n "+$((MAPPED_APPID_LINE + 1))" "$LOGDIR/dwl.stdout" | \
			awk -v out="$OUTPUT_NAME" '$1 == out && $2 == "appid" && NF == 2 { found=1; exit } END { exit !found }'; then
		UNMAP_OBSERVED=1
		break
	fi

	if [ "$(now_ms)" -ge "$UNMAP_DEADLINE" ]; then
		break
	fi
	sleep 0.02
done

if [ "$UNMAP_OBSERVED" -ne 1 ]; then
	fail_smoke "timed out (${STEP_TIMEOUT}s) waiting for dwl status to clear app_id after client close"
fi

T_CLIENT_CLOSED=$(now_ms)

set +e
env -i "${CLEAN_ENV_ARGS[@]}" \
	"WAYLAND_DISPLAY=$WAYLAND_SOCKET_NAME" \
	"$CLIENT_BIN" --ping --timeout-ms "$STEP_TIMEOUT_MS" \
	>"$LOGDIR/ping.log" 2>&1
PING_RC=$?
set -e
if [ "$PING_RC" -ne 0 ]; then
	fail_smoke "compositor failed responsiveness roundtrip after client close (rc=$PING_RC)"
fi

T_RESPONSIVE=$(now_ms)
log_info "client closed cleanly and compositor remained responsive"

# --- Phase 6: Request clean compositor shutdown ---
kill -TERM "$DWL_PID" 2>/dev/null || true
SHUTDOWN_DEADLINE=$((T_RESPONSIVE + SHUTDOWN_TIMEOUT_MS))
while kill -0 "$DWL_PID" 2>/dev/null; do
	if [ "$(now_ms)" -ge "$SHUTDOWN_DEADLINE" ]; then
		fail_smoke "clean shutdown failed: compositor (pid $DWL_PID) did not exit within ${SHUTDOWN_TIMEOUT}s after SIGTERM"
	fi
	sleep 0.02
done

set +e
wait "$DWL_PID"
DWL_RC=$?
set -e
DWL_PID=""

if [ "$DWL_RC" -ne 0 ]; then
	fail_smoke "compositor exited with non-zero status ($DWL_RC) after SIGTERM"
fi

T_SHUTDOWN=$(now_ms)

STARTUP_MS=$((T_READY - T_START))
MAP_MS=$((T_MAPPED - T_READY))
STATUS_MS=$((T_STATUS_SEEN - T_READY))
CLOSE_MS=$((T_CLIENT_CLOSED - T_CLOSE_START))
PING_MS=$((T_RESPONSIVE - T_CLIENT_CLOSED))
SHUTDOWN_MS=$((T_SHUTDOWN - T_RESPONSIVE))
TOTAL_MS=$((T_SHUTDOWN - T_START - HOLD_MS))
if [ "$TOTAL_MS" -lt 0 ]; then
	TOTAL_MS=0
fi

log_info "PASS: clean shutdown (exit 0) in ${SHUTDOWN_MS}ms; total=${TOTAL_MS}ms"

if [ "$TIMING_STDOUT" -eq 1 ] || [ -n "$TIMING_FILE" ]; then
	TIMING_REPORT=$(cat <<EOF
binary=$DWL_BIN
output=$OUTPUT_NAME
startup_ready_ms=$STARTUP_MS
client_map_ms=$MAP_MS
status_observe_ms=$STATUS_MS
client_close_ms=$CLOSE_MS
post_close_ping_ms=$PING_MS
shutdown_ms=$SHUTDOWN_MS
total_ms=$TOTAL_MS
EOF
)
	if [ "$TIMING_STDOUT" -eq 1 ]; then
		printf '%s\n' "$TIMING_REPORT"
	fi
	if [ -n "$TIMING_FILE" ]; then
		printf '%s\n' "$TIMING_REPORT" >"$TIMING_FILE"
	fi
fi
