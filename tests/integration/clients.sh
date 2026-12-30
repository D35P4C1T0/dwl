#!/bin/sh
# Exercise the exact sockets exported by dwl to its startup command.
set -eu
case "${1-}" in
native|x11|capture) backend=headless ;;
nested) backend=wayland ;;
*) echo "usage: $0 native|nested|x11|capture [dwl-binary]" >&2; exit 2 ;;
esac
binary=${2:-./dwl}
if [ "$backend" = wayland ]; then
	case "${WAYLAND_DISPLAY:?missing parent Wayland socket}" in
	/*) parent=$WAYLAND_DISPLAY ;;
	*) parent=$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY ;;
	esac
	[ -S "$parent" ]
fi
unset DISPLAY WAYLAND_DISPLAY WAYLAND_SOCKET XAUTHORITY
dir=$(mktemp -d)
pid=
cleanup() {
	result=$?
	trap - EXIT HUP INT TERM
	if [ -n "$pid" ]; then
		kill -TERM "$pid" 2>/dev/null || :
		timeout 5 tail --pid="$pid" -f /dev/null -s .05 || kill -KILL "$pid" 2>/dev/null || :
		wait "$pid" || result=1
	fi
	if [ "$result" != 0 ]; then
		cat "$dir/errors" "$dir/status" >&2 || :
	fi
	rm -rf "$dir"
	exit "$result"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
export XDG_RUNTIME_DIR="$dir" XDG_CONFIG_HOME="$dir/config"
if [ "$1" = x11 ]; then
	mkdir -p "$XDG_CONFIG_HOME/dwl"
	cat >"$XDG_CONFIG_HOME/dwl/config.toml" <<'RULES'
[[rules]]
xclass = "DwlRuleProbe"
role = "editor"
floating = true
tags = 3
[[rules]]
app_id = "DwlRuleProbe"
tags = 7
[[rules]]
role = "viewer"
tags = 2
focus_color = "#00ff00"
[[rules]]
xclass = "NextClass"
border_color = "#112233"
RULES
	"${CC:-cc}" -Wall -Wextra -o "$dir/rule-client" "$(dirname "$0")/rule-client.c" -lxcb
fi
export WLR_BACKENDS="$backend" WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 WLR_WL_OUTPUTS=1
if [ "$backend" = wayland ]; then export WAYLAND_DISPLAY="$parent"; fi
"$binary" -s 'cd "$XDG_RUNTIME_DIR" || exit 1
printf "%s\n" "$DISPLAY" >display
printf "%s\n" "$WAYLAND_DISPLAY" >socket
exec cat >status' >"$dir/out" 2>"$dir/errors" &
pid=$!
timeout 5 sh -c 'until test -s "$XDG_RUNTIME_DIR/socket"; do sleep .05; done'
WAYLAND_DISPLAY=$(cat "$dir/socket")
export WAYLAND_DISPLAY
[ -S "$dir/$WAYLAND_DISPLAY" ]
timeout 5 wayland-info >/dev/null
if [ "$1" = capture ]; then
	for n in 1 2; do
		timeout 5 grim -t ppm "$dir/frame$n.ppm"
		[ "$(head -c 2 "$dir/frame$n.ppm")" = P6 ]
	done
	timeout 5 wayland-info >/dev/null
	exit 0
fi
if [ "$1" = x11 ]; then
	DISPLAY=$(cat "$dir/display")
	export DISPLAY
	[ -n "$DISPLAY" ]
	timeout 8 python3 - "$dir/rule-client" "$(dirname "$binary")/dwlctl" <<'PYTHON'
import json, subprocess, sys, time

def ctl(*args):
    return json.loads(subprocess.check_output([sys.argv[2], *args], timeout=2))

def wait_for(predicate):
    for _ in range(100):
        if result := predicate():
            return result
        time.sleep(.02)
    raise RuntimeError(ctl("clients"))

with subprocess.Popen([sys.argv[1]], stdin=subprocess.PIPE, bufsize=0) as client:
    cid = wait_for(lambda: ctl("clients")["clients"])[0]["id"]
    initial = ctl("inspect", cid)
    assert initial["placement"]["matches"] == [1], initial
    client.stdin.write(b"r")
    wait_for(lambda: ctl("inspect", cid)["style"]["focus_color"] == "#00ff00")
    client.stdin.write(b"c")
    wait_for(lambda: ctl("inspect", cid)["style"]["border_color"] == "#112233")
    updated = ctl("inspect", cid)
    assert updated["placement"] == initial["placement"], updated
    assert updated["role"] == "viewer" and updated["xclass"] == "NextClass", updated
    assert ctl("clients")["clients"][0]["tags"] == 3
PYTHON
	awk '$2=="appid" { probe=($3=="DwlRuleProbe") }
		$2=="floating" { floating=$3 }
		$2=="tags" && probe && floating==1 && $5==3 { found=1 }
		END { exit !found }' "$dir/status"
	timeout 8 xmessage -title L0-X11 -timeout 1 L0
	title=L0-X11
else
	timeout 8 foot -c /dev/null --title=L0-native sleep 1
	title=L0-native
fi
# Require the client's title followed by an empty selection on the same output.
tries=100
until awk -v title="$title" '
	$2 == "title" && $3 == title { output=$1 }
	$1 == output && $2 == "title" && NF == 2 { closed=1 }
	END { exit !closed }
' "$dir/status"; do
	tries=$((tries - 1))
	[ "$tries" -gt 0 ] || exit 1
	sleep .05
done
timeout 5 wayland-info >/dev/null
