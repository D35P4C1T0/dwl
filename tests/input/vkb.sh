#!/usr/bin/env bash
# Headless virtual keyboard integration test for dwl.
#
# Stock check (default):
#   Alt+2, Alt+Ctrl+3, Alt+0, Alt+Tab, Alt+Tab, Alt+1 -> masks 2,6,511,6,511,1
#
# Optional --profiles check (for per-tag layout profiles):
#   Alt+m on tag 1 -> [M], Alt+2 -> []=, Alt+1 -> [M], Alt+t -> []=

set -euo pipefail

_src="${BASH_SOURCE[0]}"
case "$_src" in
	*/*) SCRIPT_DIR=$(cd "${_src%/*}" && pwd) ;;
	*)   SCRIPT_DIR=$(pwd) ;;
esac
REPO_ROOT=$(cd "$SCRIPT_DIR/../.." && pwd)
VKB_SRC="$SCRIPT_DIR/vkb-send.c"
VKB_XML="$REPO_ROOT/protocols/virtual-keyboard-unstable-v1.xml"

DWL_BIN=""
CHECK_PROFILES=0
CHECK_SCRATCH=0
STARTUP_TIMEOUT="5"
STEP_TIMEOUT="3"
SHUTDOWN_TIMEOUT="5"
DWL_DEBUG=0

WORKDIR=""
RUNDIR=""
LOGDIR=""
DWL_PID=""
DWL_HAS_PGID=0
HAS_SETSID=0
SOCK=""
OUTPUT_NAME=""
CLEANED_UP=0

usage() {
	cat <<'EOF'
Usage: tests/input/vkb.sh [OPTIONS] <dwl-binary>

Options:
  --bin PATH               Explicit path to dwl binary
  --scratch                Check scratchpad lifecycle with Foot
  --profiles               Also check per-tag layout profiles (fails on stock baseline)
  --startup-timeout SEC    Max seconds for Wayland readiness (default: 5)
  --step-timeout SEC       Max seconds per key step (default: 3)
  --shutdown-timeout SEC   Max seconds for clean SIGTERM exit (default: 5)
  --dwl-debug              Pass -d to dwl
  -h, --help               Show usage
EOF
}

die() {
	printf '[vkb] ERROR: %s\n' "$*" >&2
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

cleanup() {
	if [ "$CLEANED_UP" -eq 1 ]; then
		return
	fi
	CLEANED_UP=1

	if [ -n "$DWL_PID" ] && kill -0 "$DWL_PID" 2>/dev/null; then
		if [ "$DWL_HAS_PGID" -eq 1 ]; then
			kill -TERM -- "-$DWL_PID" 2>/dev/null || kill -TERM "$DWL_PID" 2>/dev/null || true
		else
			kill -TERM "$DWL_PID" 2>/dev/null || true
		fi
		local waited=0
		while kill -0 "$DWL_PID" 2>/dev/null && [ "$waited" -lt 40 ]; do
			sleep 0.05
			waited=$((waited + 1))
		done
		if kill -0 "$DWL_PID" 2>/dev/null; then
			if [ "$DWL_HAS_PGID" -eq 1 ]; then
				kill -KILL -- "-$DWL_PID" 2>/dev/null || kill -KILL "$DWL_PID" 2>/dev/null || true
			else
				kill -KILL "$DWL_PID" 2>/dev/null || true
			fi
		fi
		wait "$DWL_PID" 2>/dev/null || true
	fi
	DWL_PID=""

	if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
		rm -rf "$WORKDIR"
	fi
}

on_signal() {
	local sig="$1"
	printf '[vkb] interrupted by SIG%s; cleaning up\n' "$sig" >&2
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

fail_vkb() {
	local msg="$1" f
	printf '[vkb] FAIL: %s\n' "$msg" >&2
	if [ -n "$LOGDIR" ]; then
		for f in dwl.stderr dwl.stdout vkb.log build.log; do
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
		--bin)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			DWL_BIN="$2"; shift 2 ;;
		--scratch) CHECK_SCRATCH=1; shift ;;
		--profiles)
			CHECK_PROFILES=1; shift ;;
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
			printf '[vkb] ERROR: unknown option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
		*)
			[ -z "$DWL_BIN" ] || { usage >&2; exit 2; }
			DWL_BIN="$1"; shift ;;
	esac
done
[ $# -eq 0 ] || { [ -z "$DWL_BIN" ] && DWL_BIN="$1" && shift; }
[ $# -eq 0 ] || { usage >&2; exit 2; }
[ -n "$DWL_BIN" ] || { printf '[vkb] ERROR: explicit dwl binary required\n' >&2; usage >&2; exit 2; }

DWL_BIN=$(resolve_path "$DWL_BIN")
[ -f "$DWL_BIN" ] || die "dwl binary not found: $DWL_BIN"
[ -x "$DWL_BIN" ] || die "dwl binary not executable: $DWL_BIN"

CC_BIN="${CC:-cc}"
for cmd in mktemp chmod rm kill awk tail env sleep "$CC_BIN" pkg-config; do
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

WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/dwli.XXXXXX")
chmod 0700 "$WORKDIR"
RUNDIR="$WORKDIR/run"
LOGDIR="$WORKDIR/logs"
BUILDDIR="$WORKDIR/build"
mkdir -m 0700 "$RUNDIR" "$WORKDIR/home" "$WORKDIR/cfg" "$WORKDIR/cache" "$WORKDIR/data" "$BUILDDIR" "$LOGDIR"

# Compile virtual keyboard helper privately inside WORKDIR.
"$SCANNER" client-header "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.h" \
	>"$LOGDIR/build.log" 2>&1 || fail_vkb "wayland-scanner client-header failed"
"$SCANNER" private-code "$VKB_XML" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	>>"$LOGDIR/build.log" 2>&1 || fail_vkb "wayland-scanner private-code failed"

# shellcheck disable=SC2046
"$CC_BIN" -O1 -g -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow \
	-Werror=strict-prototypes -Werror=implicit -Werror=return-type \
	-Werror=incompatible-pointer-types \
	-I"$BUILDDIR" $(pkg-config --cflags wayland-client xkbcommon) \
	"$VKB_SRC" "$BUILDDIR/virtual-keyboard-unstable-v1-client-protocol.c" \
	$(pkg-config --libs wayland-client xkbcommon) \
	-o "$BUILDDIR/vkb-send" >>"$LOGDIR/build.log" 2>&1 || fail_vkb "failed to compile vkb-send"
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

if [ "$CHECK_SCRATCH" -eq 1 ]; then
	# Never open an interactive shell in an automated test.
	CLEAN_ENV+=("REAL_FOOT=$(command -v foot)")
	CLEAN_ENV[0]="PATH=$BUILDDIR:$PATH"
	cat >"$BUILDDIR/foot" <<'STUB'
#!/bin/sh
echo launch >>"$HOME/launches"
exec "$REAL_FOOT" -c /dev/null "$@" sleep 15
STUB
	chmod +x "$BUILDDIR/foot"
fi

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

# Wait for Wayland socket + virtual keyboard manager readiness.
waited=0
ready=0
while [ "$waited" -lt "$STARTUP_MS" ]; do
	if ! kill -0 "$DWL_PID" 2>/dev/null; then
		set +e; wait "$DWL_PID"; rc=$?; set -e; DWL_PID=""
		fail_vkb "compositor exited during startup (rc=$rc)"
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
[ "$ready" -eq 1 ] || fail_vkb "startup timeout (${STARTUP_TIMEOUT}s) waiting for virtual keyboard readiness"

# Wait for initial status output to discover output name and baseline mask 1.
waited=0
while [ "$waited" -lt "$STEP_MS" ]; do
	OUTPUT_NAME=$(awk '$2 == "tags" && $4 == "1" { print $1; exit }' "$LOGDIR/dwl.stdout" 2>/dev/null || true)
	[ -n "$OUTPUT_NAME" ] && break
	sleep 0.02
	waited=$((waited + 20))
done
[ -n "$OUTPUT_NAME" ] || fail_vkb "timed out waiting for initial dwl status (mask 1)"

latest_status() {
	awk -v out="$OUTPUT_NAME" '
		$1 == out && $2 == "tags"   { mask = $4 }
		$1 == out && $2 == "layout" { layout = $3 }
		END { if (mask != "" && layout != "") print mask " " layout }
	' "$LOGDIR/dwl.stdout"
}

send_and_check() {
	local combo="$1" exp_mask="$2" exp_layout="${3:-}"
	local prev_lines cur_lines st got_mask got_layout w

	kill -0 "$DWL_PID" 2>/dev/null || fail_vkb "compositor exited before '$combo'"
	prev_lines=$(awk 'END { print NR }' "$LOGDIR/dwl.stdout")

	env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
		"$VKB_BIN" --timeout-ms "$STEP_MS" "$combo" >>"$LOGDIR/vkb.log" 2>&1 \
		|| fail_vkb "vkb-send failed on '$combo'"

	w=0
	while [ "$w" -lt "$STEP_MS" ]; do
		cur_lines=$(awk 'END { print NR }' "$LOGDIR/dwl.stdout")
		st=$(latest_status)
		got_mask=${st%% *}
		got_layout=${st#* }
		if [ "$cur_lines" -gt "$prev_lines" ] || [ "$w" -ge 100 ]; then
			if [ "$got_mask" = "$exp_mask" ] && \
					{ [ -z "$exp_layout" ] || [ "$got_layout" = "$exp_layout" ]; }; then
				LAST_MASK="$got_mask"
				LAST_LAYOUT="$got_layout"
				return 0
			fi
			if [ "$cur_lines" -gt "$prev_lines" ] && [ "$w" -ge 100 ]; then
				break
			fi
		fi
		sleep 0.02
		w=$((w + 20))
	done

	if [ -n "$exp_layout" ]; then
		fail_vkb "step '$combo': expected mask=$exp_mask layout=$exp_layout, got mask=${got_mask:-<none>} layout=${got_layout:-<none>}"
	else
		fail_vkb "step '$combo': expected mask=$exp_mask, got mask=${got_mask:-<none>} (layout=${got_layout:-<none>})"
	fi
}

# --- Stock view-selection sequence ---
MASKS=()
for step in "alt+2:2" "alt+ctrl+3:6" "alt+0:511" "alt+tab:6" "alt+tab:511" "alt+1:1"; do
	combo=${step%%:*}
	exp=${step#*:}
	send_and_check "$combo" "$exp"
	MASKS+=("$LAST_MASK")
done

GOT_SEQ=$(IFS=,; printf '%s' "${MASKS[*]}")
[ "$GOT_SEQ" = "2,6,511,6,511,1" ] || fail_vkb "unexpected mask sequence: $GOT_SEQ"
printf '[vkb] stock sequence PASS on %s: masks=%s\n' "$OUTPUT_NAME" "$GOT_SEQ"

# --- Optional per-tag layout profiles sequence ---
if [ "$CHECK_PROFILES" -eq 1 ]; then
	send_and_check "alt+m" 1 "[M]"
	send_and_check "alt+2" 2 "[]="
	send_and_check "alt+1" 1 "[M]"
	send_and_check "alt+u" 1 "|M|"
	send_and_check "alt+t" 1 "[]="
	printf '[vkb] profiles sequence PASS on %s: [M],[]=[tag2],[M][tag1],|M|,[]=\n' "$OUTPUT_NAME"
fi

if [ "$CHECK_SCRATCH" -eq 1 ]; then
	scratch_step() {
		local combo=$1 expected=$2 waited=0 mask=${3:-0}
		env -i "${CLEAN_ENV[@]}" "WAYLAND_DISPLAY=$SOCK" \
			"$VKB_BIN" --timeout-ms "$STEP_MS" "$combo"
		until awk -v expected="$expected" -v mask="$mask" '
			$2 == "appid" { app=$3 }
			$2 == "tags" { occupied=$3 }
			END { exit !(app == expected && occupied == mask) }
		' "$LOGDIR/dwl.stdout"; do
			(( waited < STEP_MS )) || fail_vkb "scratchpad failed after $combo"
			sleep .02
			waited=$((waited + 20))
		done
	}
	scratch_step alt+s dwl-scratch
	scratch_step alt+s ""
	send_and_check alt+0 511
	awk '$2 == "appid" {app=$3} END {exit (app != "")}' "$LOGDIR/dwl.stdout" ||
		fail_vkb "all tags revealed hidden scratchpad"
	scratch_step alt+s dwl-scratch
	scratch_step alt+2 ""
	scratch_step alt+s dwl-scratch
	scratch_step alt+shift+c ""
	[ "$(wc -l <"$WORKDIR/home/launches")" = 1 ] || fail_vkb "duplicate scratchpad"
	scratch_step alt+s dwl-scratch
	[ "$(wc -l <"$WORKDIR/home/launches")" = 2 ] || fail_vkb "scratchpad did not respawn"
	scratch_step alt+shift+c ""
	printf '[vkb] scratchpad lifecycle PASS\n'
	scratch_step alt+a foot 2
	scratch_step alt+z "" 2
	scratch_step alt+a foot 2
	send_and_check alt+1 1
	scratch_step alt+a foot 2
	[ "$(wc -l <"$WORKDIR/home/launches")" = 3 ] || fail_vkb "duplicate run-or-raise"
	scratch_step alt+shift+c ""
	printf '[vkb] run-or-raise launch, restore and tag recall PASS\n'

fi

# --- Clean compositor shutdown ---
kill -TERM "$DWL_PID" 2>/dev/null || true
waited=0
while kill -0 "$DWL_PID" 2>/dev/null; do
	if [ "$waited" -ge "$SHUTDOWN_MS" ]; then
		fail_vkb "compositor did not exit cleanly within ${SHUTDOWN_TIMEOUT}s after SIGTERM"
	fi
	sleep 0.02
	waited=$((waited + 20))
done
set +e; wait "$DWL_PID"; rc=$?; set -e
DWL_PID=""
[ "$rc" -eq 0 ] || fail_vkb "compositor exited with non-zero status ($rc) on SIGTERM"

printf '[vkb] PASS: clean shutdown (exit 0)\n'
