# Testing the fork

## Baseline

Port commit `5762028` targets wlroots 0.21.0-dev at `9c05a3a16c4d7fcd96845a0d396320e13e1f2c77`. See [README.md](README.md) for private prefix setup. The system wlroots 0.20 package alone cannot build this tree.

Confirmed locally from a clean Git export at `41d2bf5` on CachyOS. Both builds completed and linked libwlroots-0.21.so from the private prefix. The XWayland build also linked libxcb-icccm. Earlier manual nested testing of the port mapped Foot, checked idle inhibitor destruction and exited cleanly. See the L0 results below for subsequent coverage.

## Clean build check

Run in Bash at repository root. This tests committed HEAD only. Test uncommitted changes separately in the worker's own checkout. The default local build may reuse a customized config.h. A clean export tests the shipped defaults.

```bash
(
  set -eu
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  git archive HEAD | tar -x -C "$tmp"
  cd "$tmp"
  make -j4
  ldd ./dwl | grep libwlroots-0.21
  make clean
  make -j4 XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'
  ldd ./dwl | grep libwlroots-0.21
)
```

Clean between variants. Make does not automatically rebuild when only command-line flags change. The version flag can print a version and exit nonzero, so use a client lifecycle to establish readiness.

## Test boundaries

- A0 and B0 run their own standalone tests. Report compiler, flags, expected results and exact commands. Test both successful and invalid inputs. Use deterministic inputs and no compositor dependency.
- C0 provides the first repeatable headless test. Run `make check` or `make check-smoke-verify` as described in the [harness instructions](tests/smoke/README.md). Document any missing client, protocol, or renderer dependency and retain useful errors.
- For headless tests create a unique mode-0700 runtime directory, unset inherited Wayland/X11 display and socket variables, and set `WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1`. Connect test clients only to the new socket.
- For nested tests resolve the parent Wayland socket to an absolute path **before** changing the runtime directory. Give only the compositor that parent path and `WLR_BACKENDS=wayland WLR_WL_OUTPUTS=1`. Clients must use the child socket. Do not rely on fixed socket numbers in a shared runtime directory.
- Capture output, bound startup and shutdown, and clean up owned processes after failure or interruption. A watchdog killing the compositor is a failure for a clean-shutdown test. No global process matching.
- For XWayland runtime verification use the DISPLAY assigned by the nested compositor, never the host value. Record X11 map and unmap evidence. Physical DRM, VRR, latency and suspend tests require a dedicated session.

## Evidence

Include commands, commit, configuration, result, relevant logs, skipped checks and reasons. Use [PLAN.md](PLAN.md) for the comparison protocol. Never report a benchmark or integration pass from a prototype alone.

## L0 client integration checks

From the repository root, use a temporary export as above. The driver requires GNU timeout and tail, awk, wayland-info, Foot, Xwayland and xmessage. Nested mode needs a running Wayland parent. Run these commands inside the clean build subshell after changing to the export directory.

```sh
make -j4
tests/integration/clients.sh native
tests/integration/clients.sh nested
make clean
make -j4 XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'
tests/integration/clients.sh x11
```

On CachyOS at c1d3dde, both builds passed. Headless Pixman and nested Wayland each mapped and unmapped Foot. Headless XWayland mapped and unmapped xmessage on the DISPLAY supplied to the startup child. The driver checked the title and subsequent empty selection on the same output, reconnected with wayland-info, and required clean shutdown. X11 mode correctly failed with a native-only binary. Foot warned about missing xdg-toplevel-icon and xmessage about font charsets. These tests check lifecycle, not pixel correctness.

The headless native case also passed with `CFLAGS='-O1 -fsanitize=address,undefined -fno-omit-frame-pointer'`, `ASAN_OPTIONS=detect_leaks=0` and `UBSAN_OPTIONS=halt_on_error=1`. GCC warned about a possible null format at util.h:25. Leak detection, physical outputs and comparative benchmarks remain unverified.

## Wave 0 acceptance

On local develop through f963289, clean exports passed make check on both builds, the real X11 driver, and all six verification groups including parallel runs, invalid binaries, timeout, interruption and missing dependencies. The verifier removes reaped PIDs from cleanup tracking. Repeat prototype checks with `make -C prototypes/tags test asan` (822 checks per run) and `make -C prototypes/render test test-sanitizers` (365 per run). These cover model semantics and interpolation math only. The lead added a guard after a failed profile assertion so subsequent checks cannot dereference a missing profile.

## Wave 1 integration

Run `tests/matrix/ci.sh HEAD` against a committed tree. The [matrix guide](tests/matrix/README.md) describes the four clean lanes. An invalid revision must fail before building. `make check-unit` covers master-width rounding, tag history (203 checks), and presentation statistics (512 checks). `make check` also exercises launcher selection with stub executables and the native client lifecycle.

The lead verified the integrated compositor on a private headless Pixman display using a temporary virtual keyboard client. Alt+2, Alt+Ctrl+3, Alt+0, Alt+Tab twice, then Alt+1 produced masks 2, 6, 511, 6, 511, 1 with the default nine tags. This was a manual integration check. Retain the sequence as a regression case for a future automated input fixture.

In debug mode, output reports include presented and discarded event counts and the last 256 valid presentation intervals (p50/p95/p99 in nanoseconds). A headless run emitted presentation data on shutdown. Intervals include idle time and are neither GPU render duration nor input latency. Real VRR hardware remains untested.

## M1 layout and rendering checks

The full matrix passed at a39e894. The native lane includes `make check-input` for the default nine-tag keyboard configuration. The unit suite includes 58 directional search checks and 66 scene overlay checks including pointer passthrough. Run `tests/integration/clients.sh capture` with grim to check repeated headless output capture. This catches a missing wlroots 0.21 capture-request listener.

Additional manual checks used two Foot clients on headless Pixman. Captured frames showed 8-pixel margins and a 6-pixel split at scale 1, no single-client margin, and an inactive interior changing from RGB 36 to 31 per channel at 15% dimming. Alt+G persisted across a tag round trip. Alt+Left/Right moved focus and Alt+Shift+Right swapped the focused tile. Two virtual outputs independently retained monocle and floating on tag 1. Physical outputs, hardware scanout and GPU-specific behavior remain unverified.

### M1 centered layout and scratchpads

Run `make check check-input` for the geometry suites and the default
nine-tag profile sequence, including Alt+U and Alt+T. With Foot installed,
run `tests/input/vkb.sh --profiles --scratch ./dwl` on a default build.
The private Foot wrapper runs sleep and counts launches. The test checks
hide, all-tags isolation, recall, view changes, close and respawn.

At 49f5317 all four matrix lanes passed with strict leak detection. A
separate headless Pixman check on one 1280×720 output with four Foot
windows measured three centered-layout column interiors of 279, 687 and
280 pixels. Alt+Right then Alt+= changed the right column from 347/347
to 308/386 pixels. Alt+backslash restored equal heights. Alt+Ctrl+Left
moved the scratch terminal 32 pixels, adding Shift shrank it by 32, and
Alt+Ctrl+C centered it. This check did not cover output removal, session
locking or transient dialogs on another output.

### M1 interactive tiling

Run `make check-pointer` with shipped defaults, Foot, grim and Python 3.
It compiles a private virtual input client, starts a headless 1280×720
Pixman session and samples a horizontal line in captured frames. The test
checks lone and paired borders, a 100-pixel split adjustment, the blue
drop preview, cancellation on pointer disconnect, and a completed swap
with focus on the original window. It uses no desktop input.

At ecf0338 this passed on native and ASan/UBSan builds, and all four
matrix lanes passed with strict leak detection. A separate three-window
check measured a centered master growing from 786 to 886 interior pixels
after dragging 50 pixels outward on the left. Physical hotplug, simultaneous
input devices, session lock and multiple outputs remain unverified here.

### M1 window actions and output isolation

With the default configuration run `make check-windows check-pointer check-outputs`.
The first two require Foot. The rendered geometry check also needs grim and
Python 3. The output test builds a temporary copy with 31 tags, remapping
key 9 to tag 31. It uses two headless outputs and native SHM clients.

At 52f8a63 all three checks passed normally and with ASan/UBSan, along
with all four clean matrix lanes. The output test verified view history,
independent layouts and focus recovery after the remembered client exited
while hidden. A separate three-terminal check saw a 690-pixel master
interior grow to 753 then 765 pixels. The two stack interiors changed
from 347/347 to 308/386. Escape restored both axes. Maximize filled the
usable output and restoring preserved the committed split.

These checks exercise compositor shortcuts. Client-initiated maximize and
minimize requests, physical output hotplug and exclusive-input precedence
still need dedicated tests.

### M1 launch, stacking and terminal swallowing

With shipped defaults on Linux, run `make check-swallow check-pointer`,
`tests/input/vkb.sh --profiles --scratch ./dwl` and
`tests/outputs/m1-exit.sh --scratch`. These checks use private headless
sessions, Python 3, Foot and grim. The swallowing test uses Foot's
`colors-dark.background` option to distinguish the child in captures.
It tests the default binary and a temporary build with swallowing enabled.
The ancestry unit suite includes a 65-generation process chain to check
the traversal limit.

At 25161e8 all four clean matrix lanes passed. The pointer, swallowing
and two-output scratchpad checks also passed under ASan/UBSan. The
scratchpad retained its size, centered on both outputs, restored focus
and respected fullscreen. The launcher test counted one spawn across
minimize and tag recall. The pinned window remained visible above a
maximized client and yielded to fullscreen. These scenarios do not cover
physical hotplug, mixed scales, lock surfaces or exclusive layer input.

### M1 focus precedence

Run `make check-focus` with Python 3 and wayland-protocols providing
xdg-dialog-v1 and ext-session-lock-v1. The test starts its own headless
Pixman compositor. Its three clients inherit connected sockets from the
runner. Only the private test locker is terminated in the crash scenario.

The baseline allowed Alt+J to focus a modal parent and intercepted shortcuts
from an exclusive overlay. At 4ead641, probes counted keyboard enters,
leaves and presses for ordinary and modal dialogs, an exclusive overlay
and a session lock. They confirmed focus restoration after unlock and
overlay dismissal, continued lock after locker exit, recovery using a
replacement locker and normal tag switching afterward.

All four clean matrix lanes passed, including the focus test in native
and strict sanitizer builds. The pointer, window, swallowing, keyboard and
two-output scratchpad suites also passed. The two-output run covered the
31-tag exit scenario. Physical hotplug, mixed scales, X11-specific modal
hints and real desktop lockers remain outside these headless checks.

## M2 control interface

Run `make check-unit check-ipc check-focus` with shipped defaults on Linux.
The integration test needs Python 3, foot, wayland-scanner and the same
Wayland client and xkbcommon development files as the keyboard tests.
It starts a private headless compositor and checks every query, socket
permissions, malformed packets, peer expiry, window titles, incorrect and
expired IDs, keyboard/IPC swap equivalence, directional focus and cleanup.
The focus suite checks denial under an exclusive overlay, session lock and
locker crash. No host display or input is used.

At 5eb2ab8 the native, XWayland, strict sanitizer and distribution lanes
passed. The native and sanitizer lanes run the IPC and focus checks.
Clean worker exports passed 125 parser, 271 writer and 42 CLI checks with
ASan and UBSan. The window, pointer, swallowing and two-output 31-tag tests
passed separately, as did a temporary DESTDIR install and uninstall.
Additional manual checks in private headless sessions verified stale socket
recovery, refusal to replace regular files and symlinks, preservation of a
replacement file during shutdown, and clean exit with 16 idle peers.

After B2r, all four clean lanes passed again at ac9ceb3, including the
new regression for a focused parent with a visible transient child.

## M2b live updates

Run `make check-ipc check-focus` with shipped defaults. The real server
tests now cover a stream surviving the initial request deadline, tag
selection and history, changed and unchanged responses, invalid masks,
stale IDs, extra packets, lock disconnection and refusal on lock. The
backpressure test fills all eight subscription slots, verifies busy
responses and one-shot availability, and makes 100 view changes with
no readers. The fake server checks stdout flushing and delayed packets.

All four clean lanes passed at 8f86b41. The independent watch test passed
against the integrated compositor. A separate two-output headless run
rejected a valid ID for the unselected output, then selected mask 3 only
on the selected output. The other stayed on mask 1.

All four clean lanes passed again at 7d85783 with watch.py in the matrix.
A clean native build with shipped defaults passed the IPC and stream tests
before installation. The installed binaries passed watch.py again.

## M2c view history

At f03eceb all four matrix lanes passed with pinned wlroots 9c05a3a in an
isolated Debian sid environment. The native and strict sanitizer runs
included 355 parser checks, 88 CLI checks, live subscriptions, exclusive
input and lock denial. The extended watch test failed as expected on
the old compositor at the first toggleview request.

Run `make check-unit check-ipc check-focus` with shipped defaults.
The watch test checks combined views, previous twice, empty toggles,
mixed unknown bits and unchanged history after errors. A temporary
DESTDIR install passed the watch test and a separate two-output check.
The selected output followed masks 1, 2, 3, 1, 3 while the other stayed
on 1 and rejected both new actions. Temporary uninstall succeeded.

## M2d runtime gap settings

Run `make check-unit check-ipc check-focus` with shipped defaults.
The tests use private XDG and home directories. The two-tile case
intentionally logs a line 3 error at startup and verifies the default
spacing. The single-tile test checks smart gaps, settled notifications,
no events for unchanged or rejected candidates, recovery and one startup
invocation. Lock and exclusive layer tests verify denial before file I/O.

At b95c8c8 the native, XWayland, strict ASan/UBSan and distribution lanes
passed. This included bounded file reads, 680 configuration parser checks,
361 IPC parser checks and 128 CLI checks. The sanitizer build retained the
existing compiler warning at util.h:25 seen on f03eceb. The standalone
CLI suite, 31-tag two-output scenario and both swallowing modes passed
separately. A temporary DESTDIR install passed tests/config/reload.py
before uninstall. On the old compositor the same test detected the
missing 17-pixel startup inset.

## M2e file watching

Run `make check-unit check-ipc check-focus` with shipped defaults. The
metadata tests include missing directories, edit bursts, symlink changes,
FIFOs and same-size replacement with preserved mtime. The headless tests
exercise manual and watched sessions, settled geometry, rollback, recovery,
startup command counts, lock denial and deferred changes under an exclusive
layer. The offline checker still runs without a display or control socket.

A temporary DESTDIR installation at ae77917 passed both reload scenarios.
A separate two-output run started without a configuration directory,
followed a newly created symlink and its edited target, ignored a FIFO,
recovered a regular file and accepted an immediate manual reload while
watching. Temporary uninstall succeeded.

All four clean matrix lanes passed at ae77917, including 373 IPC parser
checks and 140 CLI checks. The sanitizer build retained the compiler
warning at util.h:25 already recorded for M2d.

## M2f runtime shortcuts

At befcfe9 all four clean matrix lanes passed, including strict sanitizer
leak checks. The existing compiler warning at util.h:25 remains. The
configuration parser passed 692 checks and the CLI passed 157. A staged
install passed the headless IPC test and uninstalled successfully. The
two-output exit test also passed.

Run `make check-unit check-ipc check-focus` with shipped defaults. These
tests exercise startup, watched shortcut changes, normalized conflicts,
rollback of both sections, restoration of compiled bindings, and swap
parity with IPC. As described in docs/design/toml.md, identical TOML keys
fail during parsing at the second line. Distinct spellings of the same
shortcut reach semantic validation and report both lines and a correction.

A separate virtual keyboard probe held Alt+j for two seconds while
reloading its action from focusstack to focus-left. Focus stayed on the
right until a fresh press moved it left. Removing the repeat generation
check in a temporary build reproduced the unwanted focus change.

## M2g profile and window actions

Run `make check-unit check-ipc check-focus` with shipped defaults. The
parser covers valid values, wrong command/value combinations, invalid IDs,
embedded NULs and trailing data. The headless tests compare keyboard and
IPC resize widths, verify tag profile isolation and layout history, and
exercise stale IDs, fullscreen, floating, resize mode, transients, exclusive
input and session lock. Rejected requests and unchanged profile settings
must leave the subscription idle.

At e8add39, `make check-windows check-pointer` and
`tests/outputs/m1-exit.sh --scratch` passed. A temporary DESTDIR install
passed the IPC scenario. A separate two-output run with the installed
binaries rejected changes to the unselected output and confirmed that
all four resize directions return unchanged at their limits. Uninstall
succeeded.

All four clean matrix lanes passed at e8add39 with 617 IPC parser checks
and 167 CLI checks. The sanitizer build retained the existing compiler
warning at util.h:25. No sanitizer errors were reported.

## M2h atomic settings batches

Run `make check-unit check-ipc check-focus` with shipped defaults. The parser
suite includes the eight-step and 256-byte boundaries. Headless checks
cover late malformed steps, stale targets, policy rejection, staged resize
eligibility, cancellation, layout history and one settled notification.
The focus suite checks batch denial under exclusive input and lock.

At dd59fc3 a temporary DESTDIR installation passed the IPC and subscription
scenarios before uninstall. Window, pointer and two-output scratchpad
tests also passed. A separate two-output probe (Python Random seed 2471)
compared 500 batches of one to eight layout and gap operations against
a model of both layout slots and the gap toggle. All 287 changes, 46
no-ops and 167 rejections matched, with no change on the other output.

All four clean matrix lanes passed at dd59fc3 with 697 IPC parser checks
and 191 CLI checks. The sanitizer build retained the existing compiler
warning at util.h:25. No sanitizer errors were reported.

## M2i runtime placement

Run `make check-unit check-ipc` with shipped defaults. The pure matcher
covers case, substrings, missing metadata and ordered equality. The
headless placement test starts native clients on one and two outputs,
checks compiled and runtime precedence, missing destinations and routing,
and verifies that a bad tag mask preserves bindings, gaps and rules.
The XWayland lane runs `tests/integration/clients.sh x11 ./dwl` with a
managed XCB client that supplies WM_CLASS and WM_WINDOW_ROLE. An app_id
rule with the same class text must leave the X11 match intact.

At dc8a7b4, a staged install passed both placement sessions and uninstall.
Window, pointer, focus, terminal swallowing and two-output scratchpad
tests passed. The X11 case passed three additional runs. A separate
watched session applied a rules-only change without moving a mapped
client. A line-number-only edit and invalid tag mask emitted no event.

All four clean matrix lanes passed at dc8a7b4, including 216 CLI checks.
The sanitizer build retained the compiler warning at util.h:25. No
sanitizer errors were reported.

## M2j dynamic border rules and inspection

Run `make check-unit check-ipc check-focus check-pointer` with the shipped
defaults. The style test changes a live Foot title via OSC and compares
inspection before and after reload, rollback, omission and close. The
focus test checks lock denial. The pointer test samples actual border
pixels across focus, resize and watched reload. The XWayland lane changes
WM_WINDOW_ROLE and WM_CLASS on the same mapped window and checks that
inspection follows both changes while placement stays frozen.

All four matrix lanes passed at 14fd501 with strict leak detection in
the sanitizer lane. The config parser passed 806 checks, the IPC parser
767 and the CLI 218. The existing compiler warning at util.h:25 remains.
The staged install passed the style test and uninstall. Window, pointer
and two-output scratchpad tests passed. Additional two-output assertions
for missing destinations and destination-specific colors passed separately
on native and ASan/UBSan builds. The sanitized pixel test also passed.

## M2k keyboard and pointer profiles

Run `make check-unit check-input check-focus check-ipc`. The unit tests
exercise the profile grammar, matching and fake libinput capabilities
and setter failures. The input test creates a private seat and synthetic
wlroots backend keyboards. It checks US and German symbols, grouping,
repeat settings, matched names in the config query, rollback, unplug,
reattachment and removal of profiles. The deliberately missing layout
produces expected XKB diagnostics. No physical input device is changed.

The headless profile test verifies startup, manual reload, reordering,
atomic rejection of invalid profiles alongside a gap change and recovery.
The focus test checks that new clients still receive keyboard focus after
a short-lived virtual key sender disconnects. The IPC tests compare the
same swap via keyboard and socket and cover malformed requests and
subscriber disconnects.

At c67adbb all four matrix lanes passed, including strict leak detection,
235 device parser checks, 33 pointer checks and 218 CLI checks. A separate
ASan/UBSan build passed check-input. The staged install passed the profile
test and uninstall. Pointer, window and two-output scratchpad checks
passed. The existing compiler warning at util.h:25 remains.
