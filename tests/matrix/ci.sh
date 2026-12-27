#!/usr/bin/env bash
# Local repeatable CI matrix for dwl.
#
# Exports a committed git revision into a private mode-0700 directory and runs:
#   1. native    - clean native build, wlroots-0.21 link check, make check,
#                  and make check-smoke-verify (once)
#   2. xwayland  - clean XWayland build, link check, make check, and real
#                  headless X11 client test (tests/integration/clients.sh x11)
#   3. sanitizer - clean ASan/UBSan build + make check with explicit leak policy
#   4. dist      - make dist archive, fresh unpack, clean build, and make check

set -euo pipefail

_src="${BASH_SOURCE[0]}"
case "$_src" in
	*/*) SCRIPT_DIR=$(cd "${_src%/*}" && pwd) ;;
	*)   SCRIPT_DIR=$(pwd) ;;
esac
REPO=$(cd "$SCRIPT_DIR/../.." && pwd)
REV="HEAD"
JOBS="4"
LANE_TIMEOUT="120"
LEAK_POLICY="strict"
KEEP_LOGS_DIR=""

WORKDIR=""
LOGDIR=""
ACTIVE_PID=""
CLEANED_UP=0

usage() {
	cat <<'EOF'
Usage: tests/matrix/ci.sh [OPTIONS] [REV]

Options:
  --repo PATH              Git repository path (default: repository root)
  --jobs N                 Parallel make jobs (default: 4)
  --lane-timeout SEC       Max runtime per lane in seconds (default: 120)
  --leak-policy strict|off ASan leak check policy (default: strict -> detect_leaks=1)
  --keep-logs DIR          Copy lane logs into DIR before cleanup
  -h, --help               Show this help message
EOF
}

die() {
	printf '[matrix] ERROR: %s\n' "$*" >&2
	exit 1
}

cleanup() {
	if [ "$CLEANED_UP" -eq 1 ]; then
		return
	fi
	CLEANED_UP=1

	if [ -n "$ACTIVE_PID" ] && kill -0 "$ACTIVE_PID" 2>/dev/null; then
		kill -TERM "$ACTIVE_PID" 2>/dev/null || true
		local waited=0
		while kill -0 "$ACTIVE_PID" 2>/dev/null && [ "$waited" -lt 20 ]; do
			sleep 0.05
			waited=$((waited + 1))
		done
		kill -KILL "$ACTIVE_PID" 2>/dev/null || true
		wait "$ACTIVE_PID" 2>/dev/null || true
	fi
	ACTIVE_PID=""

	if [ -n "$KEEP_LOGS_DIR" ] && [ -n "$LOGDIR" ] && [ -d "$LOGDIR" ]; then
		mkdir -p "$KEEP_LOGS_DIR" 2>/dev/null || true
		cp -f "$LOGDIR"/*.log "$KEEP_LOGS_DIR"/ 2>/dev/null || true
	fi

	if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
		rm -rf "$WORKDIR"
	fi
}

on_signal() {
	local sig="$1"
	printf '[matrix] interrupted by SIG%s; cleaning up %s\n' "$sig" "${WORKDIR:-<none>}" >&2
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

# --- Argument parsing ---
while [ $# -gt 0 ]; do
	case "$1" in
		--repo)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			REPO="$2"
			shift 2
			;;
		--jobs)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			JOBS="$2"
			shift 2
			;;
		--lane-timeout)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			LANE_TIMEOUT="$2"
			shift 2
			;;
		--leak-policy)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			LEAK_POLICY="$2"
			shift 2
			;;
		--keep-logs)
			[ $# -ge 2 ] || { usage >&2; exit 2; }
			KEEP_LOGS_DIR="$2"
			shift 2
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
			printf '[matrix] ERROR: unknown option: %s\n' "$1" >&2
			usage >&2
			exit 2
			;;
		*)
			REV="$1"
			shift
			if [ $# -gt 0 ]; then
				printf '[matrix] ERROR: unexpected extra argument: %s\n' "$1" >&2
				usage >&2
				exit 2
			fi
			;;
	esac
done

if [ $# -gt 0 ]; then
	REV="$1"
	shift
	[ $# -eq 0 ] || { usage >&2; exit 2; }
fi

case "$JOBS" in
	''|*[!0-9]*|0) die "invalid --jobs value '$JOBS' (expected positive integer)" ;;
esac
case "$LANE_TIMEOUT" in
	''|*[!0-9]*|0) die "invalid --lane-timeout value '$LANE_TIMEOUT' (expected positive integer seconds)" ;;
esac
case "$LEAK_POLICY" in
	strict) DETECT_LEAKS=1 ;;
	off)    DETECT_LEAKS=0 ;;
	*)      die "invalid --leak-policy '$LEAK_POLICY' (expected strict or off)" ;;
esac

# --- Dependency checks ---
check_dependencies() {
	local cc_bin="${CC:-cc}"
	local cmd pkg wlr_pc_path

	for cmd in git make tar ldd timeout awk tail grep mktemp chmod rm bash \
			"$cc_bin" pkg-config wayland-scanner wayland-info Xwayland xmessage; do
		command -v "$cmd" >/dev/null 2>&1 || die "missing required tool: $cmd"
	done

	for pkg in wayland-server wayland-client wayland-protocols xkbcommon libinput xcb xcb-icccm; do
		pkg-config --exists "$pkg" || die "missing required pkg-config package: $pkg"
	done

	wlr_pc_path="${HOME:-}/.local/opt/wlroots-0.21/lib/pkgconfig"
	if ! PKG_CONFIG_PATH="${wlr_pc_path}:${PKG_CONFIG_PATH:-}" pkg-config --exists wlroots-0.21; then
		die "missing required pkg-config package: wlroots-0.21 (checked $wlr_pc_path and default paths)"
	fi
}

check_dependencies

REPO=$(cd "$REPO" && pwd)
COMMIT_SHA=$(git -C "$REPO" rev-parse --verify --end-of-options "${REV}^{commit}" 2>/dev/null) \
	|| die "invalid git revision '$REV' in $REPO"

# --- Private workspace & clean archive export ---
# Keep workspace path short so nested Wayland sockets stay well within sun_path (108 bytes).
WORKDIR=$(mktemp -d "${TMPDIR:-/tmp}/dwlm.XXXXXX")
chmod 0700 "$WORKDIR"
LOGDIR="$WORKDIR/logs"
LANE_TMP="$WORKDIR/t"
ARCHIVE="$WORKDIR/export.tar"
mkdir -m 0700 "$LOGDIR" "$LANE_TMP"

git -C "$REPO" archive --format=tar -o "$ARCHIVE" "$COMMIT_SHA"

# Isolate lanes from any ambient host display session.
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY
export TMPDIR="$LANE_TMP"

printf '[matrix] commit=%s jobs=%s lane_timeout=%ss leak_policy=%s (detect_leaks=%s)\n' \
	"$COMMIT_SHA" "$JOBS" "$LANE_TIMEOUT" "$LEAK_POLICY" "$DETECT_LEAKS"

extract_lane_dir() {
	local dir="$WORKDIR/$1"
	mkdir -m 0700 "$dir"
	tar -xf "$ARCHIVE" -C "$dir"
	printf '%s\n' "$dir"
}

export NATIVE_DIR XWAYLAND_DIR SAN_DIR DIST_SRC DIST_UNPACK
run_lane() {
	local name="$1"
	local body="$2"
	local log="$LOGDIR/$name.log"
	local start_s end_s rc

	printf '[matrix] lane %-10s running...\n' "$name"
	start_s=$(date +%s)

	timeout -k 5 "$LANE_TIMEOUT" bash -euo pipefail -c "$body" >"$log" 2>&1 &
	ACTIVE_PID=$!
	set +e
	wait "$ACTIVE_PID"
	rc=$?
	set -e
	ACTIVE_PID=""

	end_s=$(date +%s)
	if [ "$rc" -ne 0 ]; then
		if [ "$rc" -eq 124 ] || [ "$rc" -eq 137 ]; then
			printf '[matrix] lane %-10s FAIL (timed out after %ss, rc=%d)\n' \
				"$name" "$LANE_TIMEOUT" "$rc" >&2
		else
			printf '[matrix] lane %-10s FAIL (rc=%d, %ds)\n' \
				"$name" "$rc" "$((end_s - start_s))" >&2
		fi
		printf -- '--- %s.log (last 60 lines) ---\n' "$name" >&2
		tail -n 60 "$log" >&2 || true
		exit "$rc"
	fi

	printf '[matrix] lane %-10s PASS (%ds)\n' "$name" "$((end_s - start_s))"
}

# --- Lane 1: Native build + make check + harness verification once ---
NATIVE_DIR=$(extract_lane_dir "native")
run_lane "native" "
	cd \"\$NATIVE_DIR\"
	make -j'$JOBS'
	ldd ./dwl | grep -F 'libwlroots-0.21'
	make check check-input check-focus check-ipc
	make check-smoke-verify
"

# --- Lane 2: XWayland build + make check + real headless X11 client ---
XWAYLAND_DIR=$(extract_lane_dir "xwayland")
run_lane "xwayland" "
	cd \"\$XWAYLAND_DIR\"
	make -j'$JOBS' XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'
	ldd ./dwl | grep -F 'libwlroots-0.21'
	ldd ./dwl | grep -F 'libxcb-icccm'
	make check
	./tests/integration/clients.sh x11 ./dwl
"

# --- Lane 3: Sanitizer lane (ASan + UBSan with explicit leak policy) ---
SAN_DIR=$(extract_lane_dir "sanitizer")
run_lane "sanitizer" "
	cd \"\$SAN_DIR\"
	export CFLAGS='-O1 -fsanitize=address,undefined -fno-omit-frame-pointer' \
		LDFLAGS='-fsanitize=address,undefined'
	make -j'$JOBS'
	ldd ./dwl | grep -F 'libwlroots-0.21'
	ldd ./dwl | grep -F 'libasan'
	ASAN_OPTIONS='detect_leaks=$DETECT_LEAKS:halt_on_error=1:abort_on_error=0' \
	UBSAN_OPTIONS='halt_on_error=1:print_stacktrace=1' \
		make check check-focus check-ipc
"

# --- Lane 4: Dist archive build check ---
DIST_SRC=$(extract_lane_dir "dist-src")
DIST_UNPACK="$WORKDIR/dist-unpack"
mkdir -m 0700 "$DIST_UNPACK"
run_lane "dist" "
	cd \"\$DIST_SRC\"
	make dist
	set -- dwl-*.tar.gz
	[ \$# -eq 1 ]
	[ -f \"\$1\" ]
	tar -xf \"\$1\" -C \"\$DIST_UNPACK\"
	set -- \"\$DIST_UNPACK\"/dwl-*
	[ \$# -eq 1 ]
	[ -d \"\$1\" ]
	cd \"\$1\"
	make -j'$JOBS'
	ldd ./dwl | grep -F 'libwlroots-0.21'
	make check
"

printf '[matrix] PASS: all 4 lanes succeeded for %s\n' "$COMMIT_SHA"
