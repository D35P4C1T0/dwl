#!/usr/bin/env bash
# Repeatable private headless M1 exit test:
#   - Builds a private temporary 31-tag copy of dwl (TAGCOUNT=31, key 9 -> tag 31)
#     without modifying repository or user config files.
#   - Runs headless Pixman with two virtual outputs (WLR_HEADLESS_OUTPUTS=2).
#   - Exercises single, combined, all-tags, and previous views on both outputs,
#     including tag 31 (1<<30 = 1073741824) and all-31 mask (2147483647).
#   - Verifies independent per-output and per-tag layouts and view history.
#   - Maps two native clients on tag 31, switches away, closes the focused client
#     while hidden, returns, and asserts focus resolves to the surviving client.

set -euo pipefail

_src="${BASH_SOURCE[0]}"
case "$_src" in
	*/*) SCRIPT_DIR=$(cd "${_src%/*}" && pwd) ;;
	*)   SCRIPT_DIR=$(pwd) ;;
esac
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)

JOBS="4"
CHECK_SCRATCH=0
STARTUP_TIMEOUT="5"
STEP_TIMEOUT="3"
SHUTDOWN_TIMEOUT="5"
DWL_DEBUG=0
EXTRA_CFLAGS=""
EXTRA_LDFLAGS=""

WORKDIR=""
RUNDIR=""
LOGDIR=""
DWL_PID=""
DWL_HAS_PGID=0
CLIENT_A_PID=""
CLIENT_B_PID=""
CLIENT_M2_PID=""
HAS_SETSID=0
SOCK=""
MON1=""
MON2=""
CLEANED_UP=0

TAG31="1073741824"       # 1 << 30
TAG2_AND_31="1073741826" # (1 << 1) | (1 << 30)
TAG1_AND_31="1073741825" # (1 << 0) | (1 << 30)
ALL31="2147483647"       # (1 << 31) - 1

usage() {
	cat <<'EOF'
Usage: tests/outputs/m1-exit.sh [OPTIONS]

Options:
  --scratch                Also verify cross-output scratchpad (Foot) and fullscreen refusal
  --jobs N                 Parallel make jobs for temporary 31-tag build (default: 4)
  --cflags FLAGS           Extra CFLAGS passed to temporary dwl build
  --ldflags FLAGS          Extra LDFLAGS passed to temporary dwl build
  --startup-timeout SEC    Max seconds for Wayland readiness (default: 5)
  --step-timeout SEC       Max seconds per step (default: 3)
  --shutdown-timeout SEC   Max seconds for clean SIGTERM exit (default: 5)
  --dwl-debug              Pass -d to dwl
  -h, --help               Show usage
EOF
}

die() {
	printf '[m1-exit] ERROR: %s\n' "$*" >&2
	exit 1
}

parse_timeout_ms() {
	local raw="$1" label="$2" ms
	awk -v v="$raw" 'BEGIN { exit !(v ~ /^([0-9]+(\.[0-9]+)?|\.[0-9]+)$/ && (v + 0) > 0) }' \
		|| die "invalid $label '$raw'"
	ms=$(awk -v v="$raw" 'BEGIN { printf "%d", int(v * 1000 + 0.5) }')
	printf '%s\n' "$((ms > 0 ? ms : 1))"
}

terminate_pid() {
	local pid="$1" pgid="$2" waited=0
	[ -n "$pid" ] || return 0
	kill -0 "$pid" 2>/dev/null || { wait "$pid" 2>/dev/null || true; return 0; }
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
	if [ "$CLEANED_UP" -eq 1 ]; then
		return
	fi
	CLEANED_UP=1
	terminate_pid "$CLIENT_M2_PID" 0
	CLIENT_M2_PID=""
	terminate_pid "$CLIENT_B_PID" 0
	CLIENT_B_PID=""
	terminate_pid "$CLIENT_A_PID" 0
	CLIENT_A_PID=""
	terminate_pid "$DWL_PID" "$DWL_HAS_PGID"
	DWL_PID=""
	if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
		rm -rf "$WORKDIR"
	fi
}

on_signal() {
	local sig="$1"
	printf '[m1-exit] interrupted by SIG%s; cleaning up\n' "$sig" >&2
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
	printf '[m1-exit] FAIL: %s\n' "$msg" >&2
	if [ -n "$LOGDIR" ]; then
		for f in dwl.stderr dwl.stdout vkb.log client-a.stderr client-b.stderr build.log; do
			if [ -s "$LOGDIR/$f" ]; then
				printf -- '--- %s (last 40 lines) ---\n' "$f" >&2
				tail -n 40 "$LOGDIR/$f" >&2
			fi
		done
	fi
	exit 1
}

while [ $# -gt 0 ]; do
	case "$1" in
		--scratch)
			CHECK_SCRATCH=1; shift ;;
		--jobs)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			JOBS="$2"; shift 2 ;;
		--cflags)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			EXTRA_CFLAGS="$2"; shift 2 ;;
		--ldflags)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			EXTRA_LDFLAGS="$2"; shift 2 ;;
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
		*)
			printf '[m1-exit] ERROR: unknown option: %s\n' "$1" >&2
			usage >&2; exit 2 ;;
	esac
done

case "$JOBS" in
	''|*[!0-9]*|0) die "invalid --jobs '$JOBS'" ;;
esac

CC_BIN="${CC:-cc}"
for cmd in mktemp chmod rm cp kill awk tail env sleep make grep "$CC_BIN" pkg-config; do
	command -v "$cmd" >/dev/null 2>&1 || die "missing required tool: $cmd"
done
SCANNER=$(pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || command -v wayland-scanner 2>/dev/null || true)
[ -n "$SCANNER" ] && [ -x "$SCANNER" ] || die "missing required tool: wayland-scanner"
for pkg in wayland-server wayland-client wayland-protocols xkbcommon libinput; do
	pkg-config --exists "$pkg" || die "missing pkg-config package: $pkg"
done
WLR_PC="${HOME:-}/.local/opt/wlroots-0.21/lib/pkgconfig"
PKG_CONFIG_PATH="${WLR_PC}:${PKG_CONFIG_PATH:-}" pkg-config --exists wlroots-0.21 \
	|| die "missing pkg-config package: wlroots-0.21"
PROTO_DIR=$(pkg-config --variable=pkgdatadir wayland-protocols)
XDG_XML="$PROTO_DIR/stable/xdg-shell/xdg-shell.xml"
VKB_XML="$REPO_ROOT/protocols/virtual-keyboard-unstable-v1.xml"
VKB_SRC="$REPO_ROOT/tests/input/vkb-send.c"
CLI_SRC="$REPO_ROOT/tests/smoke/smoke-client.c"
for f in "$XDG_XML" "$VKB_XML" "$VKB_SRC" "$CLI_SRC" "$REPO_ROOT/config.def.h" "$REPO_ROOT/Makefile"; do
	[ -r "$f" ] || die "missing required file: $f"
done
REAL_FOOT=""
if [ "$CHECK_SCRATCH" -eq 1 ]; then
	REAL_FOOT=$(command -v foot 2>/dev/null || true)
	[ -n "$REAL_FOOT" ] && [ -x "$REAL_FOOT" ] || die "missing required tool for --scratch: foot"
	for tool in wc grim python3; do
		command -v "$tool" >/dev/null 2>&1 || die "missing tool for --scratch: $tool"
	done
fi
command -v setsid >/dev/null 2>&1 && HAS_SETSID=1

STARTUP_MS=$(parse_timeout_ms "$STARTUP_TIMEOUT" "--startup-timeout")
STEP_MS=$(parse_timeout_ms "$STEP_TIMEOUT" "--step-timeout")
SHUTDOWN_MS=$(parse_timeout_ms "$SHUTDOWN_TIMEOUT" "--shutdown-timeout")

# --- Create short private workspace (keeps Wayland socket path < 108 bytes) ---
WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/dwlo.XXXXXX")
chmod 0700 "$WORKDIR"
SRCDIR="$WORKDIR/src"
BUILDDIR="$WORKDIR/build"
RUNDIR="$WORKDIR/run"
LOGDIR="$WORKDIR/logs"
mkdir -m 0700 "$SRCDIR" "$BUILDDIR" "$RUNDIR" "$LOGDIR" \
	"$WORKDIR/home" "$WORKDIR/cfg" "$WORKDIR/cache" "$WORKDIR/data"

# --- Build private 31-tag dwl copy without touching repo/user config.h ---
cp "$REPO_ROOT/Makefile" "$REPO_ROOT/config.mk" "$REPO_ROOT/dwl.c" \
	"$REPO_ROOT/client.h" "$REPO_ROOT/ime.h" "$REPO_ROOT/util.h" \
	"$REPO_ROOT/config.def.h" "$SRCDIR/"
cp -R "$REPO_ROOT/protocols" "$REPO_ROOT/src" "$SRCDIR/"

awk '
	/^#define TAGCOUNT \(9\)$/ {
		print "#define TAGCOUNT (31)"
		tc = 1
		next
	}
	/TAGKEYS\([[:space:]]*XKB_KEY_9,[[:space:]]*8\)/ {
		print "\tTAGKEYS(                     XKB_KEY_9,           30),"
		tk = 1
		next
	}
	{ print }
	END { if (!tc || !tk) exit 1 }
' "$SRCDIR/config.def.h" >"$SRCDIR/config.def.h.tmp" \
	|| fail_test "failed to patch temporary config.def.h for TAGCOUNT=31 and key 9 -> tag 30"
mv "$SRCDIR/config.def.h.tmp" "$SRCDIR/config.def.h"

MAKE_ARGS=("-C" "$SRCDIR" "-j$JOBS")
[ -n "$EXTRA_CFLAGS" ] && MAKE_ARGS+=("CFLAGS=$EXTRA_CFLAGS")
[ -n "$EXTRA_LDFLAGS" ] && MAKE_ARGS+=("LDFLAGS=$EXTRA_LDFLAGS")
make "${MAKE_ARGS[@]}" dwl >"$LOGDIR/build.log" 2>&1 || fail_test "failed to build temporary 31-tag dwl"
DWL_BIN="$SRCDIR/dwl"

# Build the keyboard and native Wayland clients in the private directory.
"$SCANNER" client-header "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.h" \
	>>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner vkb header failed"
"$SCANNER" private-code "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	>>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner vkb code failed"
"$SCANNER" client-header "$XDG_XML" "$BUILDDIR/xdg-shell-client-protocol.h" \
	>>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner xdg header failed"
"$SCANNER" private-code "$XDG_XML" "$BUILDDIR/xdg-shell-client-protocol.c" \
	>>"$LOGDIR/build.log" 2>&1 || fail_test "wayland-scanner xdg code failed"

# shellcheck disable=SC2046
"$CC_BIN" -O1 -g -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types \
	-I"$BUILDDIR" $(pkg-config --cflags wayland-client xkbcommon) \
	"$VKB_SRC" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	$(pkg-config --libs wayland-client xkbcommon) \
	-o "$BUILDDIR/vkb-send" >>"$LOGDIR/build.log" 2>&1 || fail_test "failed to compile vkb-send"

# shellcheck disable=SC2046
"$CC_BIN" -O1 -g -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types \
	-I"$BUILDDIR" $(pkg-config --cflags wayland-client) \
	"$CLI_SRC" "$BUILDDIR/xdg-shell-client-protocol.c" \
	$(pkg-config --libs wayland-client) \
	-o "$BUILDDIR/smoke-client" >>"$LOGDIR/build.log" 2>&1 || fail_test "failed to compile smoke-client"

VKB_BIN="$BUILDDIR/vkb-send"
CLI_BIN="$BUILDDIR/smoke-client"

# --- Launch private two-output headless Pixman compositor ---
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

if [ "$CHECK_SCRATCH" -eq 1 ]; then
	CLEAN_ENV[0]="PATH=$BUILDDIR:$PATH"
	CLEAN_ENV+=("REAL_FOOT=$REAL_FOOT")
	cat >"$BUILDDIR/foot" <<'STUB'
#!/bin/sh
echo launch >>"$HOME/launches"
exec "$REAL_FOOT" -c /dev/null "$@" sleep 30
STUB
	chmod 0755 "$BUILDDIR/foot"
fi

DWL_CMD=("$DWL_BIN")
[ "$DWL_DEBUG" -eq 1 ] && DWL_CMD+=("-d")

if [ "$HAS_SETSID" -eq 1 ]; then
	env -i "${CLEAN_ENV[@]}" \
		WLR_BACKENDS=headless WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=2 WLR_LIBINPUT_NO_DEVICES=1 \
		XKB_DEFAULT_LAYOUT=us \
		setsid "${DWL_CMD[@]}" </dev/null >"$LOGDIR/dwl.stdout" 2>"$LOGDIR/dwl.stderr" &
	DWL_PID=$!
	DWL_HAS_PGID=1
else
	env -i "${CLEAN_ENV[@]}" \
		WLR_BACKENDS=headless WLR_RENDERER=pixman \
		WLR_HEADLESS_OUTPUTS=2 WLR_LIBINPUT_NO_DEVICES=1 \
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
[ "$ready" -eq 1 ] || fail_test "startup timeout (${STARTUP_TIMEOUT}s)"

# Verify two virtual outputs are reported and discover initial selmon (MON1) and MON2.
waited=0
while [ "$waited" -lt "$STEP_MS" ]; do
	mons=$(awk '
		$2 == "selmon" { sel[$1] = $3 }
		END {
			for (m in sel) {
				if (sel[m] == "1") m1 = m
				else if (sel[m] == "0") m2 = m
			}
			if (m1 != "" && m2 != "") print m1 " " m2
		}
	' "$LOGDIR/dwl.stdout" 2>/dev/null || true)
	if [ -n "$mons" ]; then
		MON1=${mons%% *}
		MON2=${mons#* }
		break
	fi
	sleep 0.02
	waited=$((waited + 20))
done
[ -n "$MON1" ] && [ -n "$MON2" ] || fail_test "did not observe two headless outputs in status"

# Read latest state for an output: "selmon|mask|occ|layout|appid|floating|fullscreen"
mon_state() {
	awk -v out="$1" '
		$1 == out && $2 == "selmon"     { sel = $3 }
		$1 == out && $2 == "tags"       { occ = $3; mask = $4 }
		$1 == out && $2 == "layout"     { lay = $3 }
		$1 == out && $2 == "appid"      { app = (NF >= 3 ? $3 : "") }
		$1 == out && $2 == "floating"   { flt = (NF >= 3 ? $3 : "") }
		$1 == out && $2 == "fullscreen" { fs  = (NF >= 3 ? $3 : "") }
		END { printf "%s|%s|%s|%s|%s|%s|%s\n", sel, mask, occ, lay, app, flt, fs }
	' "$LOGDIR/dwl.stdout"
}

assert_mon() {
	local out="$1" exp_sel="$2" exp_mask="$3" exp_lay="$4" exp_app="$5" label="$6"
	local exp_flt="${7:-*}" exp_fs="${8:-*}"
	local w=0 st sel mask occ lay app flt fs
	while [ "$w" -lt "$STEP_MS" ]; do
		kill -0 "$DWL_PID" 2>/dev/null || fail_test "compositor died before check '$label'"
		st=$(mon_state "$out")
		IFS='|' read -r sel mask occ lay app flt fs <<<"$st"
		if { [ "$exp_sel" = "*" ] || [ "$sel" = "$exp_sel" ]; } &&
		   { [ "$exp_mask" = "*" ] || [ "$mask" = "$exp_mask" ]; } &&
		   { [ "$exp_lay" = "*" ] || [ "$lay" = "$exp_lay" ]; } &&
		   { [ "$exp_app" = "*" ] || [ "$app" = "$exp_app" ]; } &&
		   { [ "$exp_flt" = "*" ] || [ "$flt" = "$exp_flt" ]; } &&
		   { [ "$exp_fs"  = "*" ] || [ "$fs"  = "$exp_fs"  ]; }; then
			return 0
		fi
		sleep 0.02
		w=$((w + 20))
	done
	fail_test "$label ($out): expected sel=$exp_sel mask=$exp_mask lay=$exp_lay app=$exp_app flt=$exp_flt fs=$exp_fs, got sel=$sel mask=$mask lay=$lay app=$app flt=$flt fs=$fs (occ=$occ)"
}

send_key() {
	kill -0 "$DWL_PID" 2>/dev/null || fail_test "compositor died before key '$1'"
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$VKB_BIN" --timeout-ms "$STEP_MS" "$1" >>"$LOGDIR/vkb.log" 2>&1 \
		|| fail_test "vkb-send failed on '$1'"
}

spawn_client() {
	local app_id="$1" ready_file="$2" log_base="$3" w=0
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$CLI_BIN" --window --app-id "$app_id" --title "$app_id" \
		--ready-file "$ready_file" --timeout-ms 30000 \
		</dev/null >"$LOGDIR/${log_base}.stdout" 2>"$LOGDIR/${log_base}.stderr" &
	SPAWNED_PID=$!
	while [ ! -f "$ready_file" ]; do
		kill -0 "$DWL_PID" 2>/dev/null || fail_test "compositor died while mapping $app_id"
		kill -0 "$SPAWNED_PID" 2>/dev/null || fail_test "client $app_id exited before mapping"
		[ "$w" -lt "$STEP_MS" ] || fail_test "timeout mapping $app_id"
		sleep 0.02
		w=$((w + 20))
	done
}

# --- 1. Single, combined, all-31, and previous views on MON1 (including tag 31) ---
assert_mon "$MON1" 1 1 "[]=" "" "initial MON1"
assert_mon "$MON2" 0 1 "[]=" "" "initial MON2"

send_key "alt+9"
assert_mon "$MON1" 1 "$TAG31" "[]=" "" "MON1 tag 31"
assert_mon "$MON2" 0 1 "[]=" "" "MON2 unchanged after MON1 tag 31"

send_key "alt+ctrl+2"
assert_mon "$MON1" 1 "$TAG2_AND_31" "[]=" "" "MON1 combined tag 2+31"

send_key "alt+0"
assert_mon "$MON1" 1 "$ALL31" "[]=" "" "MON1 all 31 tags"

send_key "alt+tab"
assert_mon "$MON1" 1 "$TAG2_AND_31" "[]=" "" "MON1 previous -> combined 2+31"

send_key "alt+tab"
assert_mon "$MON1" 1 "$ALL31" "[]=" "" "MON1 previous -> all 31 tags"

send_key "alt+9"
assert_mon "$MON1" 1 "$TAG31" "[]=" "" "MON1 single tag 31"

# --- 2. Independent views, layouts, and history on MON2 ---
send_key "alt+period"
assert_mon "$MON2" 1 1 "[]=" "" "focus MON2"
assert_mon "$MON1" 0 "$TAG31" "[]=" "" "MON1 unfocused keeps tag 31"

send_key "alt+f"
assert_mon "$MON2" 1 1 "><>" "" "MON2 tag 1 floating"

send_key "alt+9"
assert_mon "$MON2" 1 "$TAG31" "[]=" "" "MON2 tag 31 independent tile"

send_key "alt+m"
assert_mon "$MON2" 1 "$TAG31" "[M]" "" "MON2 tag 31 monocle"

send_key "alt+ctrl+1"
assert_mon "$MON2" 1 "$TAG1_AND_31" "[M]" "" "MON2 combined tag 1+31"

send_key "alt+tab"
assert_mon "$MON2" 1 1 "><>" "" "MON2 previous -> tag 1 floating"

send_key "alt+tab"
assert_mon "$MON2" 1 "$TAG1_AND_31" "[M]" "" "MON2 previous -> combined 1+31"

# --- 3. Return to MON1: verify independent history, layout change, hidden focused close ---
send_key "alt+comma"
assert_mon "$MON1" 1 "$TAG31" "[]=" "" "focus back to MON1"

send_key "alt+tab"
assert_mon "$MON1" 1 "$ALL31" "[]=" "" "MON1 independent previous -> all 31"

send_key "alt+tab"
assert_mon "$MON1" 1 "$TAG31" "[]=" "" "MON1 independent previous -> tag 31"

send_key "alt+m"
assert_mon "$MON1" 1 "$TAG31" "[M]" "" "MON1 tag 31 monocle"

spawn_client "m1-live-a" "$WORKDIR/a.ready" "client-a"
CLIENT_A_PID="$SPAWNED_PID"
assert_mon "$MON1" 1 "$TAG31" "[1]" "m1-live-a" "client A focused on MON1 tag 31"

spawn_client "m1-close-b" "$WORKDIR/b.ready" "client-b"
CLIENT_B_PID="$SPAWNED_PID"
assert_mon "$MON1" 1 "$TAG31" "[2]" "m1-close-b" "client B focused on MON1 tag 31"

# Hide tag 31 by switching to tag 2 (retaining tag 2's tile layout).
send_key "alt+2"
assert_mon "$MON1" 1 2 "[]=" "" "MON1 tag 2 hides tag 31 and keeps tile"

# Close tag 31's focused window while hidden.
kill -TERM "$CLIENT_B_PID" 2>/dev/null || true
w=0
while kill -0 "$CLIENT_B_PID" 2>/dev/null; do
	[ "$w" -lt "$STEP_MS" ] || fail_test "timed out closing hidden client B"
	sleep 0.02
	w=$((w + 20))
done
wait "$CLIENT_B_PID" || fail_test "hidden client B exited non-zero"
CLIENT_B_PID=""

# Ping compositor to ensure hidden unmap is processed while staying on tag 2.
env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
	"$CLI_BIN" --ping --timeout-ms "$STEP_MS" >/dev/null 2>&1 \
	|| fail_test "compositor ping failed after hidden client close"
assert_mon "$MON1" 1 2 "[]=" "" "MON1 stays on tag 2 with empty focus"

# Return to tag 31 via previous view: monocle stays active ([1]) and focus resolves to live client A.
send_key "alt+tab"
assert_mon "$MON1" 1 "$TAG31" "[1]" "m1-live-a" "return to tag 31 focuses surviving client A"

# Verify other tags and MON2 retained their independent settings.
send_key "alt+2"
assert_mon "$MON1" 1 2 "[]=" "" "MON1 tag 2 still tile"

send_key "alt+period"
assert_mon "$MON2" 1 "$TAG1_AND_31" "[M]" "" "MON2 still combined 1+31"
send_key "alt+1"
assert_mon "$MON2" 1 1 "><>" "" "MON2 tag 1 still floating"
send_key "alt+9"
assert_mon "$MON2" 1 "$TAG31" "[M]" "" "MON2 tag 31 still monocle"

# Measure the focused border along the two center lines after the transaction.
scratch_size() {
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" python3 - "$1" <<'PYTHON'
import subprocess, sys, time
deadline = time.monotonic() + 3
while time.monotonic() < deadline:
    ppm = subprocess.check_output(["grim", "-o", sys.argv[1], "-t", "ppm", "-"], timeout=3)
    _, size, _, pixels = ppm.split(b"\n", 3)
    w, h = map(int, size.split())
    def border(x, y):
        pos = 3 * (y*w + x)
        return pixels[pos:pos+3] == bytes((0, 85, 119))
    xs = [x for x in range(w) if border(x, h//2)]
    ys = [y for y in range(h) if border(w//2, y)]
    if (len(xs) == len(ys) == 2 and abs(sum(xs) - w + 1) <= 1
            and abs(sum(ys) - h + 1) <= 1):
        print(xs[1]-xs[0]+1, ys[1]-ys[0]+1)
        break
    time.sleep(.04)
else:
    sys.exit("scratchpad did not center on " + sys.argv[1])
PYTHON
}

# --- Optional: cross-output single-instance scratchpad & fullscreen refusal ---
if [ "$CHECK_SCRATCH" -eq 1 ]; then
	spawn_client "m2-live" "$WORKDIR/m2.ready" "client-m2"
	CLIENT_M2_PID="$SPAWNED_PID"
	assert_mon "$MON2" 1 "$TAG31" "[1]" "m2-live" "client mapped on MON2 tag 31"

	send_key "alt+comma"
	send_key "alt+9"
	assert_mon "$MON1" 1 "$TAG31" "[1]" "m1-live-a" "MON1 tag 31 focused before scratchpad"

	# Fullscreen refusal before first launch: Alt+s must not spawn or show scratchpad.
	send_key "alt+e"
	assert_mon "$MON1" 1 "$TAG31" "*" "m1-live-a" "MON1 fullscreen on" "*" 1
	send_key "alt+s"
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$CLI_BIN" --ping --timeout-ms "$STEP_MS" >/dev/null 2>&1 \
		|| fail_test "compositor ping failed after fullscreen scratch refusal"
	assert_mon "$MON1" 1 "$TAG31" "*" "m1-live-a" "scratch refused over MON1 fullscreen" "*" 1
	[ ! -e "$WORKDIR/home/launches" ] || fail_test "scratchpad spawned while fullscreen"
	send_key "alt+e"
	assert_mon "$MON1" 1 "$TAG31" "*" "m1-live-a" "MON1 fullscreen off" "*" 0

	# Show centered floating scratchpad on MON1, then hide restoring m1-live-a.
	send_key "alt+s"
	assert_mon "$MON1" 1 "$TAG31" "*" "dwl-scratch" "scratch shown on MON1" 1 0
	size=$(scratch_size "$MON1") || fail_test "MON1 scratch geometry"
	[ "$(wc -l <"$WORKDIR/home/launches")" -eq 1 ] || fail_test "expected 1 scratchpad launch"

	send_key "alt+s"
	assert_mon "$MON1" 1 "$TAG31" "*" "m1-live-a" "scratch hidden restores MON1 focus"

	# Switch to MON2, recall the same single scratchpad instance, then hide restoring m2-live.
	send_key "alt+period"
	assert_mon "$MON2" 1 "$TAG31" "[1]" "m2-live" "MON2 focused before recall"

	send_key "alt+s"
	assert_mon "$MON2" 1 "$TAG31" "*" "dwl-scratch" "scratch recalled on MON2" 1 0
	[ "$(scratch_size "$MON2")" = "$size" ] || fail_test "scratch size changed on recall"
	assert_mon "$MON1" 0 "$TAG31" "*" "m1-live-a" "MON1 keeps m1-live-a after MON2 recall"
	[ "$(wc -l <"$WORKDIR/home/launches")" -eq 1 ] || fail_test "duplicate scratchpad spawn on MON2"

	send_key "alt+s"
	assert_mon "$MON2" 1 "$TAG31" "*" "m2-live" "scratch hidden restores MON2 focus"

	# Fullscreen refusal on MON2 for an already-existing scratchpad instance.
	send_key "alt+e"
	assert_mon "$MON2" 1 "$TAG31" "*" "m2-live" "MON2 fullscreen on" "*" 1
	send_key "alt+s"
	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$CLI_BIN" --ping --timeout-ms "$STEP_MS" >/dev/null 2>&1 \
		|| fail_test "compositor ping failed after MON2 fullscreen scratch refusal"
	assert_mon "$MON2" 1 "$TAG31" "*" "m2-live" "existing scratch refused over MON2 fullscreen" "*" 1
	send_key "alt+e"
	assert_mon "$MON2" 1 "$TAG31" "*" "m2-live" "MON2 fullscreen off" "*" 0

	# Cleanly close scratchpad and MON2 client before shutdown.
	send_key "alt+s"
	assert_mon "$MON2" 1 "$TAG31" "*" "dwl-scratch" "scratch shown for cleanup" 1 0
	send_key "alt+shift+c"
	assert_mon "$MON2" 1 "$TAG31" "*" "m2-live" "scratch closed restores m2-live"
	[ "$(wc -l <"$WORKDIR/home/launches")" -eq 1 ] || fail_test "unexpected extra scratchpad launch"

	kill -TERM "$CLIENT_M2_PID" 2>/dev/null || true
	w=0
	while kill -0 "$CLIENT_M2_PID" 2>/dev/null; do
		[ "$w" -lt "$STEP_MS" ] || fail_test "timed out closing client M2"
		sleep 0.02
		w=$((w + 20))
	done
	wait "$CLIENT_M2_PID" || fail_test "client M2 exited non-zero"
	CLIENT_M2_PID=""
fi

# --- 4. Close surviving client and verify clean compositor shutdown ---
kill -TERM "$CLIENT_A_PID" 2>/dev/null || true
w=0
while kill -0 "$CLIENT_A_PID" 2>/dev/null; do
	[ "$w" -lt "$STEP_MS" ] || fail_test "timed out closing client A"
	sleep 0.02
	w=$((w + 20))
done
wait "$CLIENT_A_PID" || fail_test "client A exited non-zero"
CLIENT_A_PID=""

env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
	"$CLI_BIN" --ping --timeout-ms "$STEP_MS" >/dev/null 2>&1 \
	|| fail_test "compositor unresponsive before shutdown"

kill -TERM "$DWL_PID" 2>/dev/null || true
w=0
while kill -0 "$DWL_PID" 2>/dev/null; do
	[ "$w" -lt "$SHUTDOWN_MS" ] || fail_test "compositor did not exit cleanly within ${SHUTDOWN_TIMEOUT}s"
	sleep 0.02
	w=$((w + 20))
done
set +e; wait "$DWL_PID"; rc=$?; set -e
DWL_PID=""
[ "$rc" -eq 0 ] || fail_test "compositor exited non-zero ($rc) on SIGTERM"

if [ "$CHECK_SCRATCH" -eq 1 ]; then
	printf '[m1-exit] PASS: 2 outputs (%s, %s), 31 tags, independent layouts/history, hidden-close focus recovery, cross-output scratchpad & fullscreen refusal, clean exit 0\n' \
		"$MON1" "$MON2"
else
	printf '[m1-exit] PASS: 2 outputs (%s, %s), 31 tags, independent layouts/history, hidden-close focus recovery, clean exit 0\n' \
		"$MON1" "$MON2"
fi
