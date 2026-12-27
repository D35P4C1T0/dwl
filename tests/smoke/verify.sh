#!/usr/bin/env bash
# Verification matrix for tests/smoke/headless.sh.
#
# Exercises:
#   1. Single successful headless run with monotonic timing output
#   2. Two simultaneous successful headless runs
#   3. Invalid binary paths (missing, non-executable, immediate crash)
#   4. Startup timeout cleanup (including owned child processes and temp dirs)
#   5. Interrupted-run cleanup on SIGTERM and SIGINT mid-session
#   6. Missing required dependency check (must never count as pass)

set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
HARNESS="$SCRIPT_DIR/headless.sh"

if [ $# -ne 1 ] || [ "$1" = "-h" ] || [ "$1" = "--help" ]; then
	printf 'Usage: %s <dwl-binary>\n' "$0" >&2
	exit 2
fi

DWL_BIN="$1"
if [ "${DWL_BIN#/}" = "$DWL_BIN" ]; then
	DWL_BIN="$(cd "$(dirname "$DWL_BIN")" && pwd)/$(basename "$DWL_BIN")"
fi

if [ ! -x "$DWL_BIN" ]; then
	printf '[verify] ERROR: dwl binary is not executable: %s\n' "$DWL_BIN" >&2
	exit 1
fi

VERIFY_ROOT=$(mktemp -d "${TMPDIR:-/tmp}/dwl-smoke-verify.XXXXXX")
chmod 0700 "$VERIFY_ROOT"

OWNED_PIDS=()

cleanup() {
	local p
	for p in "${OWNED_PIDS[@]:-}"; do
		[ -n "$p" ] || continue
		if kill -0 "$p" 2>/dev/null; then
			kill -TERM "$p" 2>/dev/null || true
			sleep 0.1
			kill -KILL "$p" 2>/dev/null || true
		fi
		wait "$p" 2>/dev/null || true
	done
	rm -rf "$VERIFY_ROOT"
}
trap cleanup EXIT

assert_empty_dir() {
	local dir="$1"
	local label="$2"
	local remaining
	remaining=$(ls -A "$dir")
	if [ -n "$remaining" ]; then
		printf '[verify] FAIL (%s): leftover entries in %s:\n%s\n' "$label" "$dir" "$remaining" >&2
		exit 1
	fi
}

descendant_pids() {
	local root="$1"
	local child
	if [ ! -d "/proc/$root/task" ]; then
		return 0
	fi
	for child in $(cat "/proc/$root"/task/*/children 2>/dev/null || true); do
		printf '%s\n' "$child"
		descendant_pids "$child"
	done
}

# --- 1. Single successful run ---
printf '[verify] 1/6 single successful run...\n'
t1_tmp="$VERIFY_ROOT/t1_tmp"
mkdir -m 0700 "$t1_tmp"
TMPDIR="$t1_tmp" "$HARNESS" --timing --timing-file "$VERIFY_ROOT/t1.timing" "$DWL_BIN" \
	>"$VERIFY_ROOT/t1.out" 2>"$VERIFY_ROOT/t1.err"
grep -q '^startup_ready_ms=' "$VERIFY_ROOT/t1.timing"
grep -q '^total_ms=' "$VERIFY_ROOT/t1.timing"
assert_empty_dir "$t1_tmp" "single run"
printf '[verify] PASS 1/6 (%s)\n' "$(grep '^total_ms=' "$VERIFY_ROOT/t1.timing")"

# --- 2. Two simultaneous successful runs ---
printf '[verify] 2/6 two simultaneous successful runs...\n'
t2_tmp="$VERIFY_ROOT/t2_tmp"
mkdir -m 0700 "$t2_tmp"
TMPDIR="$t2_tmp" "$HARNESS" --timing --timing-file "$VERIFY_ROOT/t2a.timing" "$DWL_BIN" \
	>"$VERIFY_ROOT/t2a.out" 2>"$VERIFY_ROOT/t2a.err" &
pid_a=$!
OWNED_PIDS+=("$pid_a")
TMPDIR="$t2_tmp" "$HARNESS" --timing --timing-file "$VERIFY_ROOT/t2b.timing" "$DWL_BIN" \
	>"$VERIFY_ROOT/t2b.out" 2>"$VERIFY_ROOT/t2b.err" &
pid_b=$!
OWNED_PIDS+=("$pid_b")

wait "$pid_a"
unset "OWNED_PIDS[0]"
wait "$pid_b"
unset "OWNED_PIDS[1]"
assert_empty_dir "$t2_tmp" "two simultaneous runs"
app_a=$(grep -o 'app_id=[^)]*' "$VERIFY_ROOT/t2a.out")
app_b=$(grep -o 'app_id=[^)]*' "$VERIFY_ROOT/t2b.out")
if [ -z "$app_a" ] || [ -z "$app_b" ] || [ "$app_a" = "$app_b" ]; then
	printf '[verify] FAIL (simultaneous): expected distinct app_ids, got "%s" and "%s"\n' "$app_a" "$app_b" >&2
	exit 1
fi
printf '[verify] PASS 2/6 (%s vs %s)\n' "$app_a" "$app_b"

# --- 3. Invalid binary cases ---
printf '[verify] 3/6 invalid binary cases...\n'
t3_tmp="$VERIFY_ROOT/t3_tmp"
mkdir -m 0700 "$t3_tmp"

# 3a. Missing binary
set +e
TMPDIR="$t3_tmp" "$HARNESS" "$VERIFY_ROOT/does-not-exist" >"$VERIFY_ROOT/t3a.out" 2>"$VERIFY_ROOT/t3a.err"
rc=$?
set -e
if [ "$rc" -eq 0 ] || ! grep -q 'does not exist' "$VERIFY_ROOT/t3a.err"; then
	printf '[verify] FAIL (3a missing binary): rc=%s\n' "$rc" >&2
	cat "$VERIFY_ROOT/t3a.err" >&2
	exit 1
fi
assert_empty_dir "$t3_tmp" "3a missing binary"

# 3b. Non-executable file
touch "$VERIFY_ROOT/not-exec"
chmod 0644 "$VERIFY_ROOT/not-exec"
set +e
TMPDIR="$t3_tmp" "$HARNESS" "$VERIFY_ROOT/not-exec" >"$VERIFY_ROOT/t3b.out" 2>"$VERIFY_ROOT/t3b.err"
rc=$?
set -e
if [ "$rc" -eq 0 ] || ! grep -q 'not executable' "$VERIFY_ROOT/t3b.err"; then
	printf '[verify] FAIL (3b non-executable): rc=%s\n' "$rc" >&2
	cat "$VERIFY_ROOT/t3b.err" >&2
	exit 1
fi
assert_empty_dir "$t3_tmp" "3b non-executable"

# 3c. Immediately failing executable
cat >"$VERIFY_ROOT/fail-fast.sh" <<'EOF'
#!/bin/sh
echo "simulated-fatal-startup-error" >&2
exit 42
EOF
chmod 0755 "$VERIFY_ROOT/fail-fast.sh"
set +e
TMPDIR="$t3_tmp" "$HARNESS" --startup-timeout 5 "$VERIFY_ROOT/fail-fast.sh" \
	>"$VERIFY_ROOT/t3c.out" 2>"$VERIFY_ROOT/t3c.err"
rc=$?
set -e
if [ "$rc" -eq 0 ] || ! grep -q 'exit code 42' "$VERIFY_ROOT/t3c.err" || \
		! grep -q 'simulated-fatal-startup-error' "$VERIFY_ROOT/t3c.err"; then
	printf '[verify] FAIL (3c fail-fast binary): rc=%s\n' "$rc" >&2
	cat "$VERIFY_ROOT/t3c.err" >&2
	exit 1
fi
assert_empty_dir "$t3_tmp" "3c fail-fast binary"
printf '[verify] PASS 3/6 (missing, non-executable, immediate crash)\n'

# --- 4. Startup timeout cleanup ---
printf '[verify] 4/6 startup timeout cleanup...\n'
t4_tmp="$VERIFY_ROOT/t4_tmp"
mkdir -m 0700 "$t4_tmp"
t4_pids="$VERIFY_ROOT/t4.pids"
cat >"$VERIFY_ROOT/hang-startup.sh" <<EOF
#!/bin/sh
sleep 60 &
child_pid=\$!
printf '%s %s\n' "\$\$" "\$child_pid" >"$t4_pids"
wait
EOF
chmod 0755 "$VERIFY_ROOT/hang-startup.sh"

set +e
TMPDIR="$t4_tmp" "$HARNESS" --startup-timeout 0.6 "$VERIFY_ROOT/hang-startup.sh" \
	>"$VERIFY_ROOT/t4.out" 2>"$VERIFY_ROOT/t4.err"
rc=$?
set -e
if [ "$rc" -eq 0 ] || ! grep -q 'startup timeout' "$VERIFY_ROOT/t4.err"; then
	printf '[verify] FAIL (4 startup timeout): rc=%s\n' "$rc" >&2
	cat "$VERIFY_ROOT/t4.err" >&2
	exit 1
fi
if [ ! -s "$t4_pids" ]; then
	printf '[verify] FAIL (4 startup timeout): mock did not record PIDs\n' >&2
	exit 1
fi
read -r mock_pid mock_child <"$t4_pids"
if kill -0 "$mock_pid" 2>/dev/null || kill -0 "$mock_child" 2>/dev/null; then
	printf '[verify] FAIL (4 startup timeout): leftover PID alive (mock=%s child=%s)\n' \
		"$mock_pid" "$mock_child" >&2
	exit 1
fi
assert_empty_dir "$t4_tmp" "4 startup timeout"
printf '[verify] PASS 4/6 (mock=%s and child=%s cleaned up, temp dir empty)\n' \
	"$mock_pid" "$mock_child"

# --- 5. Interrupted-run cleanup (SIGTERM and SIGINT mid-session) ---
run_interrupt_case() {
	local sig="$1"
	local expected_rc="$2"
	local label="$3"
	local t_tmp="$VERIFY_ROOT/t5_${sig}_tmp"
	local out_log="$VERIFY_ROOT/t5_${sig}.out"
	local err_log="$VERIFY_ROOT/t5_${sig}.err"
	mkdir -m 0700 "$t_tmp"

	if [ "$sig" = "INT" ]; then
		if ! env --default-signal=INT true 2>/dev/null; then
			printf '[verify]   %s skipped (env --default-signal=INT unavailable)\n' "$label"
			return 0
		fi
		# Non-interactive bash sets SIG_IGN for SIGINT on backgrounded jobs;
		# restore SIG_DFL to match foreground Ctrl-C delivery.
		env --default-signal=INT TMPDIR="$t_tmp" "$HARNESS" --hold-ms 10000 "$DWL_BIN" \
			>"$out_log" 2>"$err_log" &
	else
		TMPDIR="$t_tmp" "$HARNESS" --hold-ms 10000 "$DWL_BIN" >"$out_log" 2>"$err_log" &
	fi
	local hpid=$!
	OWNED_PIDS+=("$hpid")

	# Wait until the real dwl + smoke-client are both mapped (during hold window).
	local waited=0
	while [ "$waited" -lt 5000 ]; do
		if grep -q 'observed mapped window' "$out_log" 2>/dev/null; then
			break
		fi
		if ! kill -0 "$hpid" 2>/dev/null; then
			printf '[verify] FAIL (%s): harness exited before hold phase\n' "$label" >&2
			cat "$err_log" >&2
			exit 1
		fi
		sleep 0.05
		waited=$((waited + 50))
	done
	if ! grep -q 'observed mapped window' "$out_log" 2>/dev/null; then
		printf '[verify] FAIL (%s): timed out waiting for mapped hold phase\n' "$label" >&2
		cat "$err_log" >&2
		exit 1
	fi

	# Record owned descendant PIDs (dwl and smoke-client) before sending signal.
	local tracked_pids=()
	local p
	for p in $(descendant_pids "$hpid"); do
		tracked_pids+=("$p")
	done
	if [ "${#tracked_pids[@]}" -lt 2 ]; then
		printf '[verify] FAIL (%s): expected >=2 active child PIDs (dwl + client), found %d\n' \
			"$label" "${#tracked_pids[@]}" >&2
		exit 1
	fi

	kill "-$sig" "$hpid"
	set +e
	wait "$hpid"
	local rc=$?
	OWNED_PIDS=()
	set -e

	if [ "$rc" -ne "$expected_rc" ]; then
		printf '[verify] FAIL (%s): expected exit %d, got %d\n' "$label" "$expected_rc" "$rc" >&2
		cat "$err_log" >&2
		exit 1
	fi

	for p in "${tracked_pids[@]}"; do
		if kill -0 "$p" 2>/dev/null; then
			printf '[verify] FAIL (%s): owned child pid %s still alive after SIG%s\n' \
				"$label" "$p" "$sig" >&2
			exit 1
		fi
	done

	assert_empty_dir "$t_tmp" "$label"
	printf '[verify]   %s ok (rc=%d, %d owned children cleaned up, temp dir empty)\n' \
		"$label" "$rc" "${#tracked_pids[@]}"
}

printf '[verify] 5/6 interrupted-run cleanup (SIGTERM and SIGINT)...\n'
run_interrupt_case TERM 143 "5a SIGTERM"
run_interrupt_case INT 130 "5b SIGINT"
printf '[verify] PASS 5/6\n'

# --- 6. Missing required dependency check ---
printf '[verify] 6/6 missing required dependency fails explicitly...\n'
t6_tmp="$VERIFY_ROOT/t6_tmp"
t6_bin="$VERIFY_ROOT/t6_bin"
mkdir -m 0700 "$t6_tmp" "$t6_bin"
# Populate a minimal PATH with coreutils + awk + grep + cc, omitting pkg-config.
for tool in bash env mktemp chmod rm kill grep awk tail sleep setsid cc dirname basename mkdir; do
	tool_path=$(command -v "$tool" 2>/dev/null || true)
	if [ -n "$tool_path" ]; then
		ln -sf "$tool_path" "$t6_bin/$tool"
	fi
done
set +e
env -i PATH="$t6_bin" TMPDIR="$t6_tmp" "$HARNESS" "$DWL_BIN" \
	>"$VERIFY_ROOT/t6.out" 2>"$VERIFY_ROOT/t6.err"
rc=$?
set -e
if [ "$rc" -eq 0 ] || ! grep -q 'missing required command: pkg-config' "$VERIFY_ROOT/t6.err"; then
	printf '[verify] FAIL (6 missing dependency): rc=%s\n' "$rc" >&2
	cat "$VERIFY_ROOT/t6.err" >&2
	exit 1
fi
assert_empty_dir "$t6_tmp" "6 missing dependency"
printf '[verify] PASS 6/6 (missing pkg-config rejected with exit %d)\n' "$rc"

printf '[verify] ALL 6 CHECKS PASSED\n'
