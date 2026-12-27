#!/usr/bin/env bash
# Headless integration test for M1 window actions (Task B1e):
#   Alt+b       toggle maximize (floating 1, fullscreen 0 -> restore tiling)
#   Alt+z       minimize focused window (focus restores to next visible client)
#   Alt+Shift+z restore latest minimized window on current view (skips exited)
#   Alt+v       toggle sticky across tag switches while retaining original tags
#
# Uses private runtime/temp directories, headless Pixman, Foot, and a temporary
# build of tests/input/vkb-send.c (injecting z/v/b keys if not yet present).

set -euo pipefail

_src="${BASH_SOURCE[0]}"
case "$_src" in
	*/*) SCRIPT_DIR=$(cd "${_src%/*}" && pwd) ;;
	*)   SCRIPT_DIR=$(pwd) ;;
esac
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
VKB_SRC="$REPO_ROOT/tests/input/vkb-send.c"
VKB_XML="$REPO_ROOT/protocols/virtual-keyboard-unstable-v1.xml"

DWL_BIN=""
STARTUP_TIMEOUT="5"
STEP_TIMEOUT="3"
SHUTDOWN_TIMEOUT="5"
DWL_DEBUG=0

WORKDIR=""
RUNDIR=""
LOGDIR=""
BUILDDIR=""
DWL_PID=""
DWL_HAS_PGID=0
HAS_SETSID=0
CLIENT_PIDS=()
SOCK=""
OUTPUT_NAME=""
CLEANED_UP=0

usage() {
	cat <<'EOF'
Usage: tests/windows/actions.sh [OPTIONS] <dwl-binary>

Options:
  --bin PATH               Explicit path to dwl binary
  --startup-timeout SEC    Max seconds for Wayland readiness (default: 5)
  --step-timeout SEC       Max seconds per step/wait (default: 3)
  --shutdown-timeout SEC   Max seconds for clean SIGTERM exit (default: 5)
  --dwl-debug              Pass -d to dwl
  -h, --help               Show usage
EOF
}

die() {
	printf '[windows] ERROR: %s\n' "$*" >&2
	exit 1
}

parse_timeout_ms() {
	local raw="$1" label="$2" ms
	awk -v v="$raw" 'BEGIN { exit !(v ~ /^([0-9]+(\.[0-9]+)?|\.[0-9]+)$/ && (v + 0) > 0) }' \
		|| die "invalid $label '$raw'"
	ms=$(awk -v v="$raw" 'BEGIN { printf "%d", int(v * 1000 + 0.5) }')
	printf '%s\n' "$((ms > 0 ? ms : 1))"
}

resolve_path() {
	local p="$1"
	case "$p" in
		/*) printf '%s\n' "$p" ;;
		*/*) printf '%s/%s\n' "$(cd "${p%/*}" 2>/dev/null && pwd || pwd)" "${p##*/}" ;;
		*) printf '%s/%s\n' "$(pwd)" "$p" ;;
	esac
}

stop_pid() {
	local pid="$1" pgid="${2:-0}" waited=0
	[ -n "$pid" ] && kill -0 "$pid" 2>/dev/null || return 0
	if [ "$pgid" -eq 1 ]; then
		kill -TERM -- "-$pid" 2>/dev/null || kill -TERM "$pid" 2>/dev/null || true
	else
		kill -TERM "$pid" 2>/dev/null || true
	fi
	while kill -0 "$pid" 2>/dev/null && [ "$waited" -lt 40 ]; do
		sleep 0.05
		waited=$((waited + 1))
	done
	if kill -0 "$pid" 2>/dev/null; then
		if [ "$pgid" -eq 1 ]; then
			kill -KILL -- "-$pid" 2>/dev/null || kill -KILL "$pid" 2>/dev/null || true
		else
			kill -KILL "$pid" 2>/dev/null || true
		fi
	fi
	wait "$pid" 2>/dev/null || true
}

cleanup() {
	local p
	[ "$CLEANED_UP" -eq 0 ] || return 0
	CLEANED_UP=1

	for p in "${CLIENT_PIDS[@]:-}"; do
		[ -n "$p" ] && stop_pid "$p" 0
	done
	CLIENT_PIDS=()

	if [ -n "$DWL_PID" ]; then
		stop_pid "$DWL_PID" "$DWL_HAS_PGID"
		DWL_PID=""
	fi

	if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
		rm -rf "$WORKDIR"
	fi
}

on_signal() {
	local sig="$1"
	printf '[windows] interrupted by SIG%s; cleaning up\n' "$sig" >&2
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

fail_test() {
	local msg="$1" f
	printf '[windows] FAIL: %s\n' "$msg" >&2
	if [ -n "$LOGDIR" ]; then
		for f in dwl.stderr dwl.stdout vkb.log foot.log build.log; do
			if [ -s "$LOGDIR/$f" ]; then
				printf -- '--- %s (last 30 lines) ---\n' "$f" >&2
				tail -n 30 "$LOGDIR/$f" >&2
			fi
		done
	fi
	exit 1
}

while [ $# -gt 0 ]; do
	case "$1" in
		--bin)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			DWL_BIN="$2"; shift 2 ;;
		--startup-timeout)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			STARTUP_TIMEOUT="$2"; shift 2 ;;
		--step-timeout)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			STEP_TIMEOUT="$2"; shift 2 ;;
		--shutdown-timeout)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			SHUTDOWN_TIMEOUT="$2"; shift 2 ;;
		--dwl-debug)
			DWL_DEBUG=1; shift ;;
		-h|--help)
			usage; exit 0 ;;
		--)
			shift; break ;;
		-*)
			printf '[windows] ERROR: unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
		*)
			[ -z "$DWL_BIN" ] || { usage >&2; exit 2; }
			DWL_BIN="$1"; shift ;;
	esac
done
[ $# -eq 0 ] || { [ -z "$DWL_BIN" ] && DWL_BIN="$1" && shift; }
[ $# -eq 0 ] || { usage >&2; exit 2; }
[ -n "$DWL_BIN" ] || { printf '[windows] ERROR: explicit dwl binary required\n' >&2; usage >&2; exit 2; }

DWL_BIN=$(resolve_path "$DWL_BIN")
[ -f "$DWL_BIN" ] || die "dwl binary not found: $DWL_BIN"
[ -x "$DWL_BIN" ] || die "dwl binary not executable: $DWL_BIN"

CC_BIN="${CC:-cc}"
for cmd in mktemp chmod rm kill awk grep tail env sleep foot "$CC_BIN" pkg-config; do
	command -v "$cmd" >/dev/null 2>&1 || die "missing required tool: $cmd"
done
SCANNER=$(pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || command -v wayland-scanner 2>/dev/null || true)
[ -n "$SCANNER" ] && [ -x "$SCANNER" ] || die "missing required tool: wayland-scanner"
pkg-config --exists wayland-client || die "missing pkg-config package: wayland-client"
pkg-config --exists xkbcommon || die "missing pkg-config package: xkbcommon"
[ -r "$VKB_SRC" ] || die "missing helper source: $VKB_SRC"
[ -r "$VKB_XML" ] || die "missing protocol XML: $VKB_XML"
command -v setsid >/dev/null 2>&1 && HAS_SETSID=1

STARTUP_MS=$(parse_timeout_ms "$STARTUP_TIMEOUT" "--startup-timeout")
STEP_MS=$(parse_timeout_ms "$STEP_TIMEOUT" "--step-timeout")
SHUTDOWN_MS=$(parse_timeout_ms "$SHUTDOWN_TIMEOUT" "--shutdown-timeout")

WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/dwlw.XXXXXX")
chmod 0700 "$WORKDIR"
RUNDIR="$WORKDIR/run"
LOGDIR="$WORKDIR/logs"
BUILDDIR="$WORKDIR/build"
mkdir -m 0700 "$RUNDIR" "$WORKDIR/home" "$WORKDIR/cfg" "$WORKDIR/cache" "$WORKDIR/data" "$BUILDDIR" "$LOGDIR"

# Generate private temporary copy of vkb-send.c and inject z, v, b if missing.
INJECT=""
for pair in "z:KEY_Z" "v:KEY_V" "b:KEY_B"; do
	k=${pair%%:*}
	code=${pair#*:}
	if ! grep -qE "\{[[:space:]]*\"$k\"[[:space:]]*," "$VKB_SRC"; then
		INJECT="${INJECT}"$'\t'"{ \"${k}\", ${code} },"$'\n'
	fi
done
awk -v add="$INJECT" '
	{ print }
	/key_table\[\] = \{/ && add != "" { printf "%s", add; add = "" }
' "$VKB_SRC" >"$BUILDDIR/vkb-send.c"

"$SCANNER" client-header "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.h" \
	>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner client-header failed"
"$SCANNER" private-code "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	>>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner private-code failed"

# shellcheck disable=SC2046
"$CC_BIN" -O1 -g -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types \
	-I"$BUILDDIR" $(pkg-config --cflags wayland-client xkbcommon) \
	"$BUILDDIR/vkb-send.c" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	$(pkg-config --libs wayland-client xkbcommon) \
	-o "$BUILDDIR/vkb-send" >>"$LOGDIR/build.log" 2>&1 || fail_test "failed to compile vkb-send"
VKB_BIN="$BUILDDIR/vkb-send"

CLEAN_ENV=(
	"PATH=$PATH"
	"HOME=$WORKDIR/home"
	"XDG_RUNTIME_DIR=$RUNDIR"
	"XDG_CONFIG_HOME=$WORKDIR/cfg"
	"XDG_CACHE_HOME=$WORKDIR/cache"
	"XDG_DATA_HOME=$WORKDIR/data"
)
for var in LD_LIBRARY_PATH ASAN_OPTIONS UBSAN_OPTIONS LSAN_OPTIONS; do
	[ -n "${!var:-}" ] && CLEAN_ENV+=("$var=${!var}")
done

DWL_CMD=("$DWL_BIN")
[ "$DWL_DEBUG" -eq 1 ] && DWL_CMD+=("-d")

if [ "$HAS_SETSID" -eq 1 ]; then
	env -i "${CLEAN_ENV[@]}" \
		WLR_BACKENDS=headless WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1 \
		XKB_DEFAULT_LAYOUT=us \
		setsid "${DWL_CMD[@]}" </dev/null >"$LOGDIR/dwl.stdout" 2>"$LOGDIR/dwl.stderr" &
	DWL_PID=$!
	DWL_HAS_PGID=1
else
	env -i "${CLEAN_ENV[@]}" \
		WLR_BACKENDS=headless WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=1 WLR_LIBINPUT_NO_DEVICES=1 \
		XKB_DEFAULT_LAYOUT=us \
		"${DWL_CMD[@]}" </dev/null >"$LOGDIR/dwl.stdout" 2>"$LOGDIR/dwl.stderr" &
	DWL_PID=$!
	DWL_HAS_PGID=0
fi

find_socket() {
	local c
	for c in "$RUNDIR"/wayland-*; do
		[ -S "$c" ] || continue
		case "$c" in *.lock) continue ;; esac
		printf '%s\n' "${c##*/}"
		return 0
	done
	return 1
}

waited=0
ready=0
while [ "$waited" -lt "$STARTUP_MS" ]; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e; wait "$DWL_PID"; rc=$?; set -e; DWL_PID=""
		fail_test "compositor exited during startup (rc=$rc)"
	fi
	if s=$(find_socket); then
		SOCK="$s"
		if env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
				"$VKB_BIN" --timeout-ms 250 --probe >"$LOGDIR/vkb.log" 2>&1; then
			ready=1
			break
		fi
	fi
	sleep 0.02
	waited=$((waited + 20))
done
[ "$ready" -eq 1 ] || fail_test "startup timeout (${STARTUP_TIMEOUT}s) waiting for virtual keyboard readiness"

waited=0
while [ "$waited" -lt "$STEP_MS" ]; do
	OUTPUT_NAME=$(awk '$2 == "tags" && $4 == "1" { print $1; exit }' "$LOGDIR/dwl.stdout" 2>/dev/null || true)
	[ -n "$OUTPUT_NAME" ] && break
	sleep 0.02
	waited=$((waited + 20))
done
[ -n "$OUTPUT_NAME" ] || fail_test "timed out waiting for initial dwl status (mask 1)"

# Print latest status fields as: appid|floating|fullscreen|mask|sel|occ
latest_state() {
	awk -v out="$OUTPUT_NAME" '
		$1 == out && $2 == "appid"      { app = (NF >= 3 ? $3 : "") }
		$1 == out && $2 == "floating"   { flt = (NF >= 3 ? $3 : "") }
		$1 == out && $2 == "fullscreen" { fs  = (NF >= 3 ? $3 : "") }
		$1 == out && $2 == "tags"       { occ = $3; mask = $4; sel = $5 }
		END { printf "%s|%s|%s|%s|%s|%s", app, flt, fs, mask, sel, occ }
	' "$LOGDIR/dwl.stdout"
}

wait_state() {
	local label="$1" exp_app="$2" exp_flt="$3" exp_fs="$4" exp_mask="$5" exp_sel="${6:-*}"
	local w=0 st app flt fs mask sel occ
	while [ "$w" -lt "$STEP_MS" ]; do
		kill -0 "$DWL_PID" 2>/dev/null || fail_test "compositor exited during '$label'"
		st=$(latest_state)
		IFS='|' read -r app flt fs mask sel occ <<<"$st"
		if [ "$app" = "$exp_app" ] \
				&& { [ "$exp_flt" = "*" ] || [ "$flt" = "$exp_flt" ]; } \
				&& { [ "$exp_fs" = "*" ] || [ "$fs" = "$exp_fs" ]; } \
				&& { [ "$exp_mask" = "*" ] || [ "$mask" = "$exp_mask" ]; } \
				&& { [ "$exp_sel" = "*" ] || [ "$sel" = "$exp_sel" ]; }; then
			return 0
		fi
		sleep 0.02
		w=$((w + 20))
	done
	fail_test "$label: expected app='$exp_app' flt=$exp_flt fs=$exp_fs mask=$exp_mask sel=$exp_sel, got app='${app:-}' flt='${flt:-}' fs='${fs:-}' mask='${mask:-}' sel='${sel:-}' occ='${occ:-}'"
}

send_key() {
	local combo="$1"
	kill -0 "$DWL_PID" 2>/dev/null || fail_test "compositor exited before '$combo'"
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$VKB_BIN" --timeout-ms "$STEP_MS" "$combo" >>"$LOGDIR/vkb.log" 2>&1 \
		|| fail_test "vkb-send failed on '$combo'"
}

spawn_foot() {
	local id="$1" pid
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		foot -c /dev/null --app-id="$id" --title="$id" sleep 60 \
		</dev/null >>"$LOGDIR/foot.log" 2>&1 &
	pid=$!
	CLIENT_PIDS+=("$pid")
	LAST_CLIENT_PID="$pid"
}

# --- Spawn two tiled clients on tag 1 ---
spawn_foot win-a
wait_state "map win-a" "win-a" "0" "0" "1" "1"

spawn_foot win-b
wait_state "map win-b" "win-b" "0" "0" "1" "1"
printf '[windows] mapped win-a and win-b on %s\n' "$OUTPUT_NAME"

# --- 1. Maximize toggle (Alt+b): floating 1, fullscreen 0 -> restore tiling ---
send_key "alt+b"
wait_state "maximize win-b (Alt+b)" "win-b" "1" "0" "1" "1"

send_key "alt+b"
wait_state "unmaximize win-b (Alt+b)" "win-b" "0" "0" "1" "1"
printf '[windows] PASS: maximize toggle (Alt+b)\n'

# --- 2. Minimize (Alt+z), restore (Alt+Shift+z), and hidden-client close ---
send_key "alt+z"
wait_state "minimize win-b -> focus win-a" "win-a" "0" "0" "1" "1"

send_key "alt+shift+z"
wait_state "restore win-b (Alt+Shift+z)" "win-b" "0" "0" "1" "1"

# Minimize win-b, launch win-c, minimize win-c, kill hidden win-c, restore -> win-b.
send_key "alt+z"
wait_state "re-minimize win-b -> focus win-a" "win-a" "0" "0" "1" "1"

spawn_foot win-c
WIN_C_PID="$LAST_CLIENT_PID"
wait_state "map win-c" "win-c" "0" "0" "1" "1"

send_key "alt+z"
wait_state "minimize win-c -> focus win-a" "win-a" "0" "0" "1" "1"

stop_pid "$WIN_C_PID" 0
env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
	"$VKB_BIN" --timeout-ms "$STEP_MS" --probe >>"$LOGDIR/vkb.log" 2>&1 \
	|| fail_test "compositor unresponsive after hidden client exit"

send_key "alt+shift+z"
wait_state "restore skips closed win-c -> win-b" "win-b" "0" "0" "1" "1"
printf '[windows] PASS: minimize/restore and hidden-client close\n'

# --- 3. Sticky toggle (Alt+v) across tag switches, retaining original tags ---
send_key "alt+v"
send_key "alt+2"
wait_state "sticky win-b visible on tag 2 with original tag 1" "win-b" "0" "0" "2" "1"

send_key "alt+1"
wait_state "sticky win-b back on tag 1" "win-b" "0" "0" "1" "1"

send_key "alt+v"
send_key "alt+2"
wait_state "unstick win-b -> empty tag 2" "" "" "" "2" "0"

send_key "alt+1"
wait_state "unstick win-b remains on original tag 1" "win-b" "0" "0" "1" "1"
printf '[windows] PASS: sticky toggle and original-tag retention (Alt+v)\n'

# --- 4. Close clients and verify clean compositor shutdown ---
send_key "alt+shift+c"
wait_state "close win-b -> focus win-a" "win-a" "0" "0" "1" "1"

send_key "alt+shift+c"
wait_state "close win-a -> empty view" "" "" "" "1" "0"

kill -TERM "$DWL_PID" 2>/dev/null || true
waited=0
while kill -0 "$DWL_PID" 2>/dev/null; do
	if [ "$waited" -ge "$SHUTDOWN_MS" ]; then
		fail_test "compositor did not exit cleanly within ${SHUTDOWN_TIMEOUT}s after SIGTERM"
	fi
	sleep 0.02
	waited=$((waited + 20))
done
set +e; wait "$DWL_PID"; rc=$?; set -e
DWL_PID=""
[ "$rc" -eq 0 ] || fail_test "compositor exited with non-zero status ($rc) on SIGTERM"

printf '[windows] PASS: clean shutdown (exit 0)\n'
