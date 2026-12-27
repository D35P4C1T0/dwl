#!/bin/sh
set -eu
unset DWL_LAUNCHER WAYLAND_DISPLAY DISPLAY
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
./dwl -h | grep -q 'Alt+Shift+Q'
if PATH="$dir" ./dwl -l 2>"$dir/error"; then exit 1; fi
grep -q DWL_LAUNCHER "$dir/error"
for cmd in tofi-drun wofi fuzzel wmenu-run 'my menu'; do
	cat >"$dir/$cmd" <<'STUB'
#!/bin/sh
printf '%s:%s\n' "${0##*/}" "$*"
STUB
	chmod +x "$dir/$cmd"
	case "$cmd" in
	tofi-drun) expected='tofi-drun:--drun-launch=true' ;;
	wofi) expected='wofi:--show drun' ;;
	'my menu') export DWL_LAUNCHER="$dir/$cmd"; expected="$cmd:" ;;
	*) expected="$cmd:" ;;
	esac
	[ "$(PATH="$dir" ./dwl -l)" = "$expected" ]
done
if DWL_LAUNCHER="$dir/missing" PATH="$dir" ./dwl -l 2>"$dir/error"; then exit 1; fi
grep -q "$dir/missing" "$dir/error"
