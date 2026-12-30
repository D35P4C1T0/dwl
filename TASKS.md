# Assignment board

Lead-maintained. **Ready** means assignable once. Active means claimed. Review means a reachable commit was returned. Integrated means reproduced and accepted on develop. Planned cards need a write scope and acceptance tests from the lead before assignment.

## Wave 0 — Integrated

| ID | Owner | Status | Deliverable | Branch / base / result |
| --- | --- | --- | --- | --- |
| L0 | Codex lead | Integrated | Baseline verification and extraction boundaries | develop / 30bed75, 79b992d |
| A0 | Gemini A | Integrated | Executable tag semantics | task/A0 / c1d3dde → 6427709 |
| B0 | Gemini B | Integrated | Renderer audit and timing prototype | task/B0 / c1d3dde → f963289 |
| C0 | Gemini C | Integrated | Reproducible client smoke test | task/C0 / c1d3dde → ef85ce8 |

All four assignments started from local develop at `c1d3ddec6d6559650d7435c126be97bed1a9a86a`. All three workers may read the entire tree. The following write scopes are disjoint.

### L0 — Establish the integration baseline

- Own shared files and coordination. Verify default and XWayland builds from committed files. Record native, nested and actual X11 runtime coverage separately.
- Map lifetime and include dependencies. Select the smallest behavior-preserving extraction after C0 is available. Avoid moving symbols relied upon by a pending worker without coordinating the change.
- Review C0 first, wire it into `make check`, then review A0 and B0 independently. Decide which prototypes to promote and which to retire. Record actual results in TESTING.md and decisions in DECISIONS.md.
- Exit when the smoke test is repeatable, worker proposals have decisions, and the next cards have concrete interfaces. L0 can start now and finish after the handoffs.

### A0 — Per-output tag state

**Write only** `docs/design/tag-state.md` and `prototypes/tags/`. Requires only the baseline.

- Trace Monitor, Client, view, toggleview, tag, toggletag, setlayout, setmfact, incnmaster, focus and monitor removal. Explain what belongs to a tag, a view, a client, or an output.
- Build a small standalone C model and table-driven tests without wlroots. Model current/previous mask and primary tag, per-tag layout settings, and all-tags state. Follow PLAN.md M1. Define deterministic behavior for one tag, empty masks, out-of-range bits, and disappearing focused clients.
- Exercise 1, 9 and 31 tags, two outputs, repeated previous-view toggles, combined views, all-tags entry/exit, and independent settings. Run with strict warnings and UBSan. Include a one-command test and exact expected results.
- Deliver an integration sketch with proposed types, operations, ownership, migration points and open questions. Explain any community patch reuse. No production changes or new layout implementations.

### B0 — Rendering feasibility

**Write only** `docs/design/rendering.md` and `prototypes/render/`. Requires only the baseline.

- Trace snapshot, transaction scheduling, configure acknowledgments, timeout, output frames, damage, capture, and destruction in the current code. Identify where animation can run without resizing clients every frame.
- Inspect the pinned wlroots headers and a named SceneFX revision. Record source links, dependency constraints, build evidence if possible, and incompatible APIs. Separate verified results from unknowns. Keep experiments isolated and leave installed libraries unchanged.
- Build a standalone C interpolation prototype using a supplied monotonic timestamp and no GPU. Test start/end, zero duration, interrupted motion with continuous position, skipped frames, and cancellation. Provide a one-command deterministic test. Distinguish math tests from actual frame performance.
- Recommend one first renderer change, a fallback without SceneFX, lifetime rules for retained buffers, lock/capture exclusions and measurement points. No production effects or renderer replacement.

### C0 — Safe smoke-test harness

**Write only** `tests/smoke/`. Requires only the baseline. Coordinate the root Makefile through the lead.

- Supply `tests/smoke/headless.sh` and a README. Accept an explicit binary path. Use headless Pixman, a private runtime directory and one virtual output. Detect readiness by connecting, validate expected globals, map a native test window, observe its app ID in dwl status, close the client, verify responsiveness and request clean compositor shutdown.
- Use bounded waits, failure diagnostics, traps, and only owned PIDs. Avoid host sockets, user startup files and shared temporary filenames. Document dependencies. A missing required tool must never count as a pass.
- Demonstrate two simultaneous successful runs plus invalid binary, startup timeout and interrupted-run cleanup. Report any unavailable checks. Provide a proposed `make check` recipe and an initial timing method. Leave CI, X11 runtime and comparative benchmarks for follow-ups.

## Wave 1 — First assignments integrated

L1 on develop and A1, B1, C1 on task/A1, task/B1, task/C1 started from 62d31b858d6eaf14872acae234b73aee2fd4431e. Existing isolated worker directories were reused with fresh branches.

| Task | Source → integrated | Adapter or follow-up |
| --- | --- | --- |
| L1 | b2935fd, bea0845, 0036e7e | Master width, launcher/help, runtime IDs and action validation contract |
| A1 | 2ede274 → 2fd4fb1 | f315b52 replaces all tagset readers and view actions |
| B1 | fe25060 → 1cd269e | ad841c7 attaches output listeners with reset and cleanup |
| C1 | 13be1df → da4d9b4 | 0a8ad56 strengthens quoting and sanitizer coverage |

The cards below are historical. The broader Wave 1 feature set remains in progress.

### L1 — Lead

First extract master_width per ARCHITECTURE.md in a standalone commit with table tests, both builds and make check. Then handle M0 launcher discovery, missing-helper diagnostics and first-login help separately. Define runtime IDs and action validation before IPC or history. Review A1/B1/C1 and integrate each through narrow adapters.

### A1 — Production view selection

**Integrated. Original scope** `src/tags.c`, `src/tags.h`, `tests/tags/`. Implement the pure mask and history portion of D09. Expose a pair of views (mask, zero-based primary, all flag) and init, select, toggle and previous operations on caller-owned state. Return changed, unchanged or invalid without mutation on error. Keep profiles and focus in the caller. No client registry, allocations or wlroots includes. Provide standalone strict C tests covering 1/9/31 tags, invalid bits, all-tags exits, independent outputs and exact history restoration under UBSan. Supply call examples for view and toggleview.

### B1 — Presentation statistics

**Integrated. Original scope** `src/render/pacing.c`, `src/render/pacing.h`, `tests/pacing/`. Implement a bounded per-output accumulator consuming monotonic nanoseconds, presented/discarded flag and refresh interval in nanoseconds. Return sample counts, discarded count, and interval percentiles with documented window and units. Reset on output changes. Test equal/backward timestamps, dropped events, variable refresh, wraparound and independent outputs. No timers, scene mutation, or fabricated latency measurements. Supply listener and teardown examples against pinned headers for the lead. Dimming follows separately after hit testing is addressed.

### C1 — Repeatable build matrix

**Integrated. Original scope** `tests/matrix/`. Provide a local CI entry script and README that export a specified committed revision to a private directory, run clean native and XWayland builds, make check on both, the harness verification once, and the real headless X11 client case. Add a sanitizer lane with explicit leak policy and a dist archive build check. Bound runtimes, fail clearly on missing tools, and clean up on failure. Demonstrate success and an intentional failure. No package installation, network setup or hosted workflow changes.

## Subsequent waves — Planned

These are scheduling groups. [PLAN.md](PLAN.md) defines feature acceptance. The lead expands each item into a small card before work begins. Split items further when they span independent reviews.

| Wave | Lead | A · Window management | B · Rendering | C · Infrastructure |
| --- | --- | --- | --- | --- |
| 1 | L1 extraction, IDs and action contracts | A1 integrate tag state, then gaps and directional actions | B1 damage-aware dimming, timing and borders | C1 CI and X11 tests, then config validation |
| 2 | L2 transactions and integration profiling | A2 scratchpads, scrolling and split layouts | B2 motion, corners, effects fallback | C2 reload, socket, subscriptions and dwlctl |
| 3 | L3 undo/redo and state reconciliation | A3 groups, swallowing and snapping | B3 overview, previews and effects | C3 command palette, hints and gestures |
| 4 | L4 persistent sessions and monitor recovery | A4 projects and rules | B4 privacy, gaming and performance | C4 session integration, benchmarks and migration |

Require stable IDs before history or IPC, committed geometry before moving previews, and a capture policy before caching thumbnails. Assign a separate reviewer for risky rendering, locking, input and IPC changes.

## Wave 1 follow-up — M1 (integrated)

Use the existing dedicated worker worktrees with fresh branches task/A1b, task/B1b and task/C1b from the commit adding this section. Lead owns all production wiring and root Makefile. Keep each contribution small.

- **L1b (integrated)** Own per-output tag profiles, remembered focus, smart inner and outer gaps, bindings, integration and tests. Preserve local config.h.
- **A1b (integrated)** Write only src/layouts/direction.[ch] and tests/direction/. Implement deterministic four-way geometric neighbor selection in pure C. Use a streaming best-candidate API so the caller can iterate clients once without allocation. Prefer orthogonal overlap, then edge distance and center alignment with stable ID tie-break. Provide optional wrap fallback and strict standalone tests for overlap, ties, extreme coordinates and wrap. Caller filters visibility, output and fullscreen.
- **B1b (integrated)** Write only src/render/dim.[ch] and tests/dim/. Implement a small plain wlroots 0.21 input-transparent dim overlay helper for the client interior. Verify actual wlr_scene_node_at hit passthrough with a standalone test, including underlying surface or buffer, resize, disable and destruction. No scene scans or toggling nodes for every mouse event. If rectangles block picking use an input-rejecting single-pixel scene buffer or propose a proven alternative. Document lifetime and capture limitations. No compositor wiring.
- **C1b (integrated)** Write only tests/input/ and protocols/virtual-keyboard-unstable-v1.xml (preserve license and provenance). Create a concise repeatable headless virtual keyboard integration test accepting an explicit binary. Assert stock Alt+2, Alt+Ctrl+3, Alt+0, Alt+Tab twice, Alt+1 yields masks 2,6,511,6,511,1. Support an optional extra check for the lead's new profiles via --profiles: Alt+m on tag 1, Alt+2 sees tile, Alt+1 sees monocle, Alt+t resets. Stock baseline cannot pass that optional check yet. Use private sockets, timeouts, cleanup. No host input. Pinned protocol XML available at /tmp/tmp.TfhcQGIDhm/wlr/protocol/virtual-keyboard-unstable-v1.xml.

All three branches started from 13a3ac3. A1b 6611cbf landed as 5bab53e with f67feaf wiring. B1b bb14736 and C1b b091811 landed as 1a7e083 and 8ccdf9e with a39e894 wiring. L1b added profiles in 8429006, smart gaps in 9dd85d5 and restored output capture in deed98b. Remaining M1 work includes centered master, stack weights, scratchpads, floating controls and drag previews. No follow-up card is assigned yet.

## M1 follow-up — profiles and floating windows (integrated)

Fresh branches task/A1c, task/B1c, task/C1c in existing isolated worktrees from this card commit. No production wiring by workers. Keep contributions small and provide standalone strict tests and a usage example.

- **L1c (integrated)** Lead owns named scratchpads, integration, bindings, build and end-to-end checks.
- **A1c (integrated)** Only src/layouts/columns.[ch] and tests/columns/. Pure C horizontal planning for ordinary and centered master. Caller supplies already outer-inset width, total count, master count, ratio, desired inner gap, minimum width, centered flag. Return up to three column x offsets, widths, counts plus pure index-to-column function. First masters center, alternating remaining clients right then left. One slave falls back to normal two columns, zero masters gives one column. Preserve master_width rounding, handle tiny widths and gaps safely. Reuse master.c. No vertical geometry.
- **B1c (integrated)** Only src/layouts/weights.[ch] and tests/weights/. Pure C per-window integer weights (default 100, step 25, bounds 25..400). Implement saturating adjustment and row height calculation given remaining height including gaps, remaining row count, inner gap, minimum row height, current weight, remaining total weight (int64_t). Preserve stock equal division rounding, reserve minima where possible and give last row remainder. Test extremes, include constraints feedback example. No horizontal geometry.
- **C1c (integrated)** Only src/layouts/floating.[ch] and tests/floating/. Pure C geometry helpers for floating window move by dx/dy, resize by dw/dh and center within usable area. Signed coordinates, safe arithmetic, minimum dimensions, bounds clamping and oversized window handling. Provide struct and tests. No wlroots dependency. Caller handles key bindings and client constraints.

All three branches started from bd1cc2d. A1c 0b350ae landed as 730942f,
B1c 25721ed as 84536f8 and C1c 82c18bf as 8aaae0f. L1c added scratchpads
in 714e2cd and integrated the three helpers in 49f5317. All three workers
are available. M1 still needs multi-output exit tests, smart borders,
split adjustment, drag previews and the remaining window actions in PLAN.md.

## M1 interactive tiling (integrated)

Existing worker worktrees, branches task/A1d, task/B1d, task/C1d from this card commit. No shared wiring by workers.

- **L1d (integrated)** Lead owns smart borders, pointer split and drag-to-swap integration, build, bindings and end-to-end testing.
- **A1d (integrated)** Only src/layouts/split.[ch] and tests/split/test_split.c. Pure C function float split_ratio(float initial, double start_x, double current_x, int available_width, int centered, int left_edge) for horizontal drag from either edge of a centered master (double signed delta, reverse for left), ordinary master right divider (single delta). Clamp to 0.1f..0.9f, reject invalid inputs safely. Strict standalone tests, no wlroots.
- **B1d (integrated)** Only src/render/preview.[ch] and tests/preview/test_preview.c. Minimal reusable input-transparent scene overlay for tile drop target, reuse dim.[ch] if possible. Caller owns state, parent dedicated scene tree above clients below lock. Provide init, show at absolute x/y/width/height, hide, finish, safe failure, standalone test for picking, movement, hiding and cleanup with pinned wlroots. No compositor wiring.
- **C1d (integrated)** Only tests/pointer/ and protocols/wlr-virtual-pointer-unstable-v1.xml from /tmp/tmp.TfhcQGIDhm/wlr/protocol/ (credit provenance). Build a small test client using virtual keyboard + virtual pointer for one Alt+Ctrl+left or right drag between absolute coordinates in 1280x720. Require explicit private test socket, never host. Use tests/input/vkb-send.c as reference. Provide build/run instructions. Verify on private headless base compositor, new bindings not present yet. No server harness needed.

All three workers started from 163548a. A1d 2b36ac7 landed as c735b08,
B1d 4fad721 as 22ea674 and C1d 9bf90f0 as c5b4a47. L1d added smart borders
in 445fa57, pointer integration in e135a63 and disconnect cancellation in
ecf0338. All workers are available. M1 still needs its two-output exit
scenario, keyboard resize mode, remaining window actions and precedence tests.

## M1 window actions and output isolation (integrated)

Start from this card commit in existing dedicated branches task/A1e, task/B1e and task/C1e. No shared wiring. Lead adds keys z,v,b,r,left,right,up,down,esc,period,comma in tests/input/vkb-send.c after assignment. For local builds generate a private temporary copy of that C file with required keys injected after key_table[] = { if missing. Never edit shared files.

- **L1e (integrated)** Lead owns keyboard resize mode, minimize/restore, sticky and maximize, bindings, integration, tests and docs.
- **A1e (integrated)** Only src/layouts/resize.[ch] and tests/resize/test_resize.c. Pure C value state for keyboard resize: struct resize_state { float ratio; int weight; }; function struct resize_state resize_step(struct resize_state current, int horizontal, int vertical, int fine); horizontal and vertical signs only, positive increases ratio by .05f (.01f fine) or weight by 25 (5 fine), saturate ratio .1f.. .9f and weight as weights.h via existing helpers. Handle nonfinite float safely. Strict tests. Caller handles key mapping and rollback.
- **B1e (integrated)** Only tests/windows/. Implement concise standalone private headless integration test taking explicit dwl binary, reuse tests/input/vkb-send.c and Foot. Alt+z minimizes focused window, Alt+Shift+z restores latest on current view, Alt+v toggles sticky across tag switches on this output (retains original tags), Alt+b toggles maximize (floating 1, fullscreen 0 while maximized, restore tiling). Verify via status with two clients, focus restoration, hidden client close if feasible. Baseline lacks bindings so expect failure at new behavior. No PIL or host input.
- **C1e (integrated)** Only tests/outputs/. Implement repeatable private headless M1 exit test, two outputs, 31 tags, focus after hidden client exits, independent layouts and view history per PLAN.md. Build temporary copy of current sources with modified config.def.h TAGCOUNT 31 and TAGKEYS for tag index 30 on key 9, use existing vkb-send.c with period/comma as described above. No changes to user's config. Keep concise and run against your base.

All three workers started from 73b9492. A1e 84572fd landed as 650c05e,
B1e 71c0981 as 55c3508 and C1e 538c585 as 60c29e3. L1e added window
actions in 6b7fe79 and resize mode and integration checks in 52f8a63.
The M1 two-output scenario passed. All workers are available. See PLAN.md
for remaining window actions and focus precedence coverage.

## M1 launch and stacking (integrated)

Use existing isolated worktrees, branches task/A1f, task/B1f and task/C1f from this card commit. No shared wiring. Prefer small additions to existing harnesses.

- **L1f (integrated)** Lead owns optional terminal swallowing, always-on-top, run-or-raise, scratchpad integration and checks.
- **A1f (integrated)** Only src/ancestry.[ch] and tests/ancestry/test_ancestry.c. Implement int process_descends_from(pid_t child, pid_t ancestor) for opt-in terminal swallowing. Linux /proc parent traversal bounded to 64, handle stat names containing spaces, parentheses and newline, invalid or equal PIDs, failures and non-Linux return false. No shell, no wlroots. Concise strict tests using fork, ensure cleanup. Advisory placement only.
- **B1f (integrated)** Only tests/windows/swallow.py. Concise (<180 lines) private headless test using two native Foot clients, one spawning another as child. Accept explicit dwl binary built with -DSWALLOW_TERMINALS=1. Outer app ID foot, child app ID swallow-child. Check child fills output (smart borders, grim ppm), terminal returns on child exit and remains usable. Also support --disabled to verify default two tiles. Private runtime, no interactive shell, bounded cleanup. Test disabled on base.
- **C1f (integrated)** Only tests/outputs/m1-exit.sh and tests/outputs/README.md. Extend existing test with optional --scratch flag using real Foot with private wrapper that runs sleep. Verify Alt+s shows centered scratch on MON1, hides restoring previous focus, Alt+period then Alt+s recalls same single instance on MON2, hide restores MON2 focus, no duplicate spawn. Include fullscreen refusal if feasible (temporary vkb key e). Use existing harness, test on base, limit diff to relevant pieces.

All three workers started from d3251cd. A1f a4f0df9 landed as 48bffa5,
B1f 0d76f4c as 8cfe8bc and C1f facf18c as 8d111c0. L1f added launch
and pinning in f3f9f22, swallowing and geometry checks in 25161e8.
Workers are available. M1 still needs dedicated lock, transient dialog
and exclusive layer checks before closing the focus precedence card.

## M1 focus precedence (integrated)

Existing worktrees, task/A1g, task/B1g, task/C1g from this card commit. Each worker writes one small Wayland test role against tests/focus/role.h only. Lead owns runner, common surface/SHM/keyboard implementation, tests and build. No main, registry listener or environment setup in role files. role_global is called for every advertised global, role_start after registry roundtrip, role_finish after command on stdin before final display roundtrip. Call watch_focus once before mapping the target surface. paint attaches and commits a buffer, caller acks first. Fail via fail(). Use generated headers named <protocol>-client-protocol.h. Test with wayland-scanner + cc -Itests/focus -Wall -Wextra -Werror -c in private temp dir; lead runs integration. No host connections.

- **L1g (integrated)** Lead owns production focus policy, shared harness, integration and M1 verification.
- **A1g (integrated)** Only tests/focus/dialog.c. xdg-shell parent app_id focus-parent then transient child focus-dialog via set_parent after parent configured, use xdg-dialog-v1 set_modal if available. Watch child. Respond to pings. Destroy child then parent on finish.
- **B1g (integrated)** Only tests/focus/layer.c. wlr-layer-shell-unstable-v1 overlay with exclusive keyboard, small 200x100 surface, no exclusive zone. Watch overlay. Clean destroy.
- **C1g (integrated)** Only tests/focus/lock.c. ext-session-lock-v1 single output lock, watch lock surface, ack and paint, require locked event before clean unlock on finish. No real session use.

All three workers started from 4e377dd. A1g d7caf40 landed as e9cd77a,
B1g b6200b0 as 4113604 and C1g 685671e as 4a0a940. L1g added the
shared probes and policy in 4ead641. M1 passed its exit scenario. All
workers are available. M2 begins with typed action dispatch and the
read-only query interface in PLAN.md.

## M2 first control socket

Integrated on local develop from base `a578ce5` in the three existing worktrees.
A2a on task/A2a went from ccc78f0 to a981da1, B2a on task/B2a from a7158a0 to 174d0e6 and C2a on task/C2a from 0ed7e19 to cf97828. L2a wired and tested the combined implementation at 5eb2ab8.

Original contract follows. Read src/ipc/protocol.h. Wire format one AF_UNIX SOCK_SEQPACKET each way, no trailing newline or NUL. Request ASCII "v1 clients" (or outputs, tags, bindings, capabilities) or "v1 swap 42 left" (or focus, other directions). Response UTF-8 JSON starting exactly {"ok":true, or {"ok":false, up to IPC_REPLY_MAX bytes. Keep small, no new dependencies. No shared wiring.

- **L2a (integrated)** Lead owns socket server, typed dispatch, query adapters, integration, packaging and end-to-end checks.
- **A2a (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Implement ipc_parse as declared, success 1 error 0, no partial out on failure. Strict length-delimited exact lowercase single spaces, positive decimal uint64 mapping ID no leading zeros, directions left right up down. No allocation, no sscanf. Strict tests including overflow, nonterminated input and embedded NUL.
- **B2a (integrated)** Only src/ipc/json.[ch] and tests/ipc/test_json.c. Small bounded JSON writer struct json initialized by void json_init(struct json *j, char *buf, size_t cap); void json_printf(struct json *j, const char *fmt, ...); void json_string(struct json *j, const char *s); fields size_t len and int failed. Capacity includes NUL. Sticky failure on truncation. Escape controls, quotes, backslashes, preserve UTF-8, replace invalid sequences safely. No allocations. Strict unit tests.
- **C2a (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Standalone small Linux CLI dwlctl clients|outputs|tags|bindings|capabilities or dwlctl swap|focus ID direction. Use protocol.h, join argv with version prefix, reject embedded whitespace/control, server parses (do not link parse.c). Connect IPC_SOCKET_FMT under absolute XDG_RUNTIME_DIR, WAYLAND_DISPLAY required simple basename no slash. SO_PEERCRED same euid, bounded timeout, handle MSG_TRUNC, print JSON + newline to stdout, nonzero exit on false or error. --help. Test private fake server. No host socket use.

- **B2r (reviewed)** Read-only integration review by Gemini B from task/B2a with git show 5eb2ab8. Check server lifetime, locking and directional dispatch. Report concrete correctness issues to the lead. No files or commits.

L2a follow-up applied B2r findings. Guard both swap participants against visible children, report fullscreen denial separately, handle small kernel packet limits and clean up on startup pipe or fork failure. Added a focused parent regression to check-focus.

## M2b — live status and tag selection

Integrated from fb9c660. The parser on task/A2b went from 4732506 to aa5181c, stream tests on task/B2b from f02883c to 514fd9d and CLI on task/C2b from 6e4157d to 0a33f7d. L2b landed at 8f86b41.

Wire contract extends v1. "v1 view OUTPUT_ID MASK" takes two positive decimal numbers, no leading zero, uint64_t id and uint32_t mask. Only selected enabled output and masks within TAGCOUNT allowed by compositor. Returns changed bool as for swap. "v1 subscribe" receives {"ok":true,"event":"ready"} then zero or more {"ok":true,"event":"state"} packets after settled changes. These are invalidations to requery, no payload. Coalescing allowed. Disconnect on lock, client data after subscribe, or backpressure. CLI prints and flushes each packet plus newline, waits indefinitely between events, exits nonzero on any error or unexpected EOF. One-shot commands unchanged.

- **A2b (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Extend strict parser and tests to cover subscribe and view. Update positional struct initializers, verify unchanged output on errors including mask. No compositor policy.
- **B2b (integrated)** Only tests/ipc/watch.py. Standalone Python integration test taking ./dwl ./dwlctl arguments. Private Linux headless Pixman one output, stock config, no host env. Use raw seqpacket subscription, verify ready and event after view to tag 2, requery settled tags. Check out-of-range mask and wrong id rejected, no-op unchanged, extra input closes stream, idle subscription survives 1.5s, one-shots responsive. Bounded deadlines, cleanup. Compile-check locally. Lead runs against integrated binary. No other changes.
- **C2b (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Extend CLI and private fake server tests per contract, help includes view and subscribe. Stream only for exact subscribe. Bound first reply, retain peer credential and packet validation. Test delayed second event, errors/EOF and flushed output.
- **L2b (integrated)** Lead owns event loop and subscriber isolation, view dispatch, lock cleanup, packaging, integration and tests.

- **A2r (reviewed, no confirmed findings)** Read-only L2b integration review via git show of the assigned commit. Stay on task/A2b. Review server lifecycle, lock and scheduling changes only. Return findings without edits or commits.

## M2c — View history actions and configuration research

All four Gemini Neon High workers started from local develop at 0c8505e1ff4f67a3d8f6c4348f2384adecda2e9e in separate worktrees. Antigravity runs task/A2c and task/B2c. Antigravity 2 runs task/C2c and task/D2c.

Extend v1 with `toggleview OUTPUT_ID MASK` and `previous OUTPUT_ID`. Same decimal, spacing, output targeting, input ownership and reply rules as view. Previous takes no mask (zero internally) and swaps current and previous views. Toggle XORs the current mask in place, preserving history. Reject unknown bits and empty results without mutation. Preserve all existing commands. The compositor shares the keybinding dispatch path.

- **A2c (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Parse both operations using the existing request fields and shared numeric checks. Verify exact arity, boundaries, malformed packets including embedded NUL, unchanged output on errors and zero mask on previous. Run strict C tests and UBSan.
- **B2c (integrated)** Only tests/ipc/watch.py. Extend the private headless scenario to check toggle into a combined view, settled notification and requery, previous twice restoring both masks, wrong output, empty XOR and unknown bits rejected with history intact. Reuse existing bounded waits and cleanup. Syntax check and demonstrate detection of missing commands on base in a private clean build. Lead runs positive integration.
- **C2c (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Extend help and private fake server tests for both commands, exact packets, one-shot replies and error exit. Preserve server-side parsing, stream behavior and timeouts. Run strict CLI build and full fake server suite.
- **D2c (integrated)** Only docs/design/toml.md. Address D08 with a concise comparison of at least two C TOML parsers. Cite upstream revisions, maintenance evidence, licenses and distribution obligations, supported TOML versions, diagnostics for syntax and duplicate keys, ownership, build requirements and limitations for field locations. Recommend a choice and sketch bounded candidate validation, reload rollback and tests for M2. Distinguish verified facts from unknowns. Check evidence against upstream sources where accessible, report unavailable checks. No installs, vendoring or dependency changes.
- **L2c (integrated)** Own shared protocol, compositor adapters, integration, review, documentation and decision on D08.

A2c 85994bc landed as c52ece5, B2c 274b747 as ca70541 and C2c 4645acf as 6b5a4fb.
L2c dispatch and lock coverage landed in f03eceb. D2c 4818e76 was condensed
in 36b42aa with corrections to the release pin and reload failure handling.
All four assignments are complete. D14 selects the parser. M2d follows with configuration loading.

## M2d — Runtime gap settings

Use src/config/runtime.h and D14. The initial schema accepts only optional
`[gaps]` keys `inner` and `outer` (integers 0–256) and `smart` (boolean).
Missing keys use compiled defaults on every load. Empty files are valid.
Startup without a usable file keeps defaults. Explicit reload failures
preserve active settings. No host configuration or display in tests.
Use strict C warnings and UBSan for C tests. Keep all test artifacts private.

- **A2d (integrated)** Only src/config/read.c and tests/config/test_read.c. Implement config_read for explicit paths or absolute XDG_CONFIG_HOME then absolute HOME/.config fallback plus /dwl/config.toml. Open nonblocking, regular files only, bound reads even on growth, handle EINTR, reject embedded NUL, close on every path. CONFIG_MISSING only on ENOENT. Test lookup, errors, byte limits, FIFO without writer, directories, NUL, repeated reads and cleanup. No TOML parsing.
- **B2d (integrated)** Only src/config/parse.c and tests/config/test_parse.c. Implement config_parse using ../vendor/tomlc17/tomlc17.h, enable UTF-8 checking, validate entire schema, reject unknowns, invalid types, ranges and duplicate keys. Provide line, field and corrective hints on semantic errors, preserve syntax messages and extract available line. Reject ambiguous NUL keys. Test defaults, boundaries, malformed input, rollback and repeated calls under sanitizers. Compile vendor separately with -std=c17 -Wall -Wextra.
- **C2d (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Add offline dwlctl config check [PATH] via config_load with zeroed defaults (validation only), no socket or display needed. Print success on stdout or path:line: message on stderr, nonzero on missing, invalid or wrong arity. Add help and one-shot dwlctl reload (v1 reload, no path). Update standalone test compilation to include src/config/{read,parse,load}.c and src/vendor/tomlc17/tomlc17.c when integrated. Add private CLI tests for check, XDG lookup, diagnostics and fake reload success/error. Use a temporary stub for missing config_load locally, lead runs integrated suite.
- **D2d (integrated)** Only tests/config/reload.py. Private headless Pixman integration test accepting ./dwl ./dwlctl paths. Follow tests/ipc/check.py. Use a private XDG_CONFIG_HOME, one Foot tile, smart=false and outer=17 at startup. Verify settled geometry, changed reload, unchanged reload, invalid and missing files preserving geometry, and successful recovery to compiled defaults. Check subscription after change and startup command runs once if feasible. Bounded waits, owned cleanup. Reply JSON is ok with changed bool or ok false with error config for load failures. Syntax check and demonstrate failure against base in a private export using ~/.local/opt/dwl-m2c/run make -j4 and the same wrapper for tests. Lead runs positive integration.
- **L2d (integrated)** Own shared interfaces, third-party source, config_load, build, IPC parser, guarded reload and startup, transaction integration, review and documentation. No file watching or batches in this slice.

All four Gemini Neon High worktrees start at local develop
`cdee9b8af7255f098935502f4a473ba28f3b12f0`. Antigravity runs task/A2d
and task/B2d. Antigravity 2 runs task/C2d and task/D2d.

A2d 883f572 landed with private deterministic reader tests in d19445d.
B2d 56b650f landed as 5637f52 and D2d 63a87b4 as 75a3547. C2d cf009e0
landed with L2d in b95c8c8 after shared setup cdee9b8 and 309c165.
All four assignments are complete. Remaining M2 work includes file
watching, binding diagnostics, rules, device profiles and atomic batches.

## M2e — Opt-in file watching and active settings

Start dwl with `-w` to watch the runtime file. Default remains manual.
Sample file metadata every 250 ms when unlocked and input ownership permits.
A change must be stable for two samples before loading. Missing or invalid
files preserve active settings. Resume from the latest file after a block.
Linux `dwlctl config show` sends exactly `v1 config show` and returns
`{"ok":true,"watching":true,"gaps":{"inner":6,"outer":8,"smart":true}}`
with current values, including compiled defaults and ignoring profile toggles.
This read-only query works under an exclusive overlay, and returns locked
during session lock. Existing config check remains offline.

- **A2e (integrated)** Only src/config/watch.c and tests/config/test_watch.c. Implement watch.h with stat, comparing device, inode, size, mtime and ctime including nanoseconds. Compare individual fields. Missing, inaccessible or nonregular resets stability, retry on reappearance. No timers, reads or callbacks. Compact deterministic private tests for initial baseline, missing parent, creation, same-size atomic replacement with preserved mtime, burst, deletion, recreation, symlink, FIFO, independent watches. Strict C11 and UBSan, -Isrc/config. Keep production under 90 lines and tests near 120.
- **B2e (integrated)** Only tests/focus/check.py. Extend existing private focus test with -w and private valid config. Under exclusive layer edit gaps and wait beyond two polls, verify config show still old. Edit again under lock, verify show denied, unlock under layer and verify old settings, release layer and wait bounded for latest values. Preserve all existing checks. Keep diff focused, no new tools. Syntax check and verify baseline behavior using private export. Lead runs positive test.
- **C2e (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Add config show to help and route exactly those two arguments over normal one-shot transport. Preserve offline check and wrong arity handling. Private fake server tests for exact wire, success, locked and usage errors. Run standalone suite. Keep changes concise.
- **D2e (integrated)** Only tests/config/reload.py. Reuse existing private harness to run an additional -w scenario. Test automatic geometry update on in-place edit and repeated atomic replacements, invalid/missing rollback, recreation and recovery, effective config show and no startup replay. Check manual mode stays manual after 0.8 s on a valid edit before explicit reload. Bounded waits, cleanup and focused changes, aim under 110 new lines. Syntax check and verify baseline behavior using private export. Lead runs positive test.
- **L2e (integrated)** Own timer, config path and reload integration, IPC parser and query, build, review, docs and full verification.

Use private exports and `~/.local/opt/dwl-m2c/run make -j4` then the same
wrapper for headless tests. No host configuration or display. Prior tasks
are complete. Each returning worker takes only its new assignment.

The four returning Gemini Neon High workers started at local develop
`473618038581988857807b24ff2e8b6288158c84` in the clean M2d worktrees.
Antigravity runs task/A2e and task/B2e. Antigravity 2 runs task/C2e and task/D2e.

A2e cc30a8b landed as 50b5db4, B2e d49c77c as 7cfc46e, C2e 83ad46e
as 13f4062 and D2e 82ca929 as ae77917. L2e integrated the watcher and
IPC query in 34dbfc8. The four workers are settled and available for reuse.

## M2f — Runtime shortcuts and conflict diagnostics

Optional TOML `[bindings]` maps quoted shortcuts to strings, for example
`"Alt+j" = "previous"`. See src/config/bindings.h. Up to 64 shortcuts.
Modifier names Alt, Ctrl, Shift and Super are ASCII case insensitive,
in any order without repeats. Require Alt or Super. Separate tokens with
one +, no whitespace. Final key is one ASCII letter (canonical lowercase),
digit or Left, Right, Up, Down, Tab, Return, space (case insensitive,
canonical spelling as listed). Actions are exact lowercase previous,
togglegaps, focus-left, focus-right, focus-up, focus-down, swap-left,
swap-right, swap-up, swap-down. No spawn. Runtime shortcuts override
matching compiled normal entries. Resize shortcuts retain priority.
Omission restores defaults. Reject normalized duplicates and report both
lines, the offending shortcut and a correction. Apply gaps and bindings
as one candidate. Keep config show unchanged. The bindings query returns
one effective row per normal shortcut, with runtime rows using the exact
action string above, standard XKB name, numeric modifiers and mode normal.

- **A2f (integrated)** Only src/config/chord.c and tests/config/test_chord.c. Implement config_chord. Pure C, no deps, no allocations. Strict length slices including embedded NUL, malformed modifiers and keys, case and order, unchanged output on errors. Test with strict C11 and UBSan, -Isrc/config. Aim under 100 lines per file.
- **B2f (integrated)** Only src/config/bindings.c. Implement config_bindings_parse for tomlc17's bindings value, using config_chord. Preserve error->path, set line and concise actionable message on failure. Reject non-tables, oversized tables, invalid strings including escaped NUL, unknown actions and normalized conflicts. Keep lines local to validation. Return a fresh owned result in source order only on success. No globals or allocations. Strict compile, exercise with temporary stub or reachably committed A2f via git show. Lead supplies permanent integration tests. Aim under 130 lines.
- **C2f (integrated)** Only tests/ipc/test_ctl.py. Add chord and bindings to standalone CONFIG_SRCS. Compact offline config check cases for accepted shortcuts, normalized conflicts with both line numbers and a correction, unknown actions, modifiers, types, escaped NUL, more than 64 entries and mixed gaps. Use private fixtures. Syntax check, demonstrate missing support against base via prebuilt ./dwlctl in a private export. Lead runs positive suite. Aim under 85 new lines.
- **D2f (integrated)** Only tests/ipc/check.py. Extend existing private headless virtual keyboard scenario. Use Alt+j (compiled focusstack) overridden to previous, assert effective bindings query, real keyboard view history, duplicate conflict preserving bindings and gaps, omission restores compiled action. Preserve existing checks. Bounded waits, no host files. Base lacks bindings support, syntax check and verify expected negative with clean export using ~/.local/opt/dwl-m2c/run make -j4 then the same wrapper for tests. Lead runs positive suite. Aim under 70 new lines.
- **L2f (integrated)** Own runtime config migration, parser integration, build, key dispatch and repeat safety, bindings query, additional tests, docs and verification. Each returning worker takes only its new assignment. No other changes.

All four Gemini Neon High workers reused their isolated worktrees from
M2e at local develop `75db735c1c028bd19f4dc5deb1718ad568f0c2f6`.
Antigravity runs task/A2f and task/B2f. Antigravity 2 runs task/C2f and task/D2f.

A2f aa3440c landed as 8852973, B2f ed4ba8a as ef88f5d, C2f bf43227
as 84b915a and D2f 79cbfc0 as 009a06c. L2f integrated validation,
dispatch and effective binding queries in befcfe9. All four threads
are settled and available for reuse.

## M2g — Shared output and window actions

Strict v1 commands (same syntax in dwlctl without v1). Positive decimal
session IDs. Layout and gaps require the selected enabled output ID.
Window commands require the focused mapped client on it. Wrong or stale
targets return invalid_target, policy failures blocked. Repeated explicit
values succeed with changed false and no notifications. Preserve lock and
grab guards. See src/actions.h and src/ipc/protocol.h.

- layout OUTPUT tile|monocle|floating|centered|previous
- gaps OUTPUT on|off|toggle
- floating CLIENT on|off|toggle
- fullscreen CLIENT on|off|toggle
- resize CLIENT left|right|up|down (one normal tiled resize step)

- **A2g (integrated)** Only src/output_actions.h, included by dwl.c just before queries.h. Implement static ActionResult dispatchoutput(SettingAction a) handling layout and gaps. Lead checks controlblocked first. Validate selected output, use profile, find configured layouts by arrange callback plus centered, previous swaps slots, no-op for identical explicit selection. Extract existing setlayout mutation as static ActionResult applylayout(const Layout *next) (NULL previous, preserve arbitrary compiled layouts). Update symbol, arrange, status on change. Lead routes compiled setlayout through applylayout and gaps through dispatchoutput. Verify strict build in private export with temporary include and callers.
- **B2g (integrated)** Only src/window_actions.h included by dwl.c just before queries.h. Implement static ActionResult dispatchwindow(SettingAction a) for floating/fullscreen/resize. Lead checks controlblocked first. Validate focused enabled visible mapped client and keyboard surface, windowaction, floating restrictions, allow fullscreen exit, resize tiled only in tile/centeredmaster. Use existing setters. Extract resizearrow step mutation into static ActionResult applyresizestep(Client *c, const ResizeStep *step) for reuse by lead after modal checks. Avoid effects on no-ops. Verify build via private export with temporary include and callers.
- **C2g (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Parse all five exact commands above to IPC_SETTING with id, kind and value (ValueFloating is layout floating). Preserve strict grammar and unchanged out on failure. Add comprehensive positive and malformed tests. Run strict parser suite. Lead owns dwlctl and CLI tests.
- **D2g (integrated)** Only tests/ipc/check.py. Extend existing headless scenario with effective commands, wrong IDs, blocked resize while floating/fullscreen, no-ops, restoration and keyboard parity where possible. tags rows gain boolean gaps_enabled. Preserve later checks. Aim under 90 lines. Verify syntax and expected unsupported baseline in private export. Lead runs positive suite.
- **L2g (integrated)** Shared contracts, routing, keyboard integration, CLI, notifications, documentation and tests. No batches this wave.

Use clean private git archive exports with ~/.local/opt/dwl-m2c/run make -j4
and the same wrapper for headless tests. No changes outside write scopes.

The four returning Gemini Neon High threads started on local develop
`c810e4d80fe995f09f3bfa788c6908fdd4301087`. Antigravity runs task/A2g
and task/B2g. Antigravity 2 runs task/C2g and task/D2g.

A2g b010e52 landed as 43b7cf2, B2g 7b74c69 as 5f43244, C2g e32a82e
as c8497d0 and D2g d8df62e as 83cebe6. L2g integrated the five actions
in e8add39. All four threads are settled and available for reuse.

## M2h — Atomic settings batches

One packet uses `v1 batch gaps 1 off layout 1 centered resize 42 right`.
The CLI accepts the same tokens without v1. One to eight consecutive
triples, no separators, normal 256 byte cap. Only the five M2g settings
are allowed. Syntax errors return invalid_request. Resolve targets and
policy in order against staged state. invalid_target or blocked aborts
everything and adds a one-based numeric failed field. Lock denial stays
locked. Success returns normal ok and changed for the net result (include
layout history). No-op and rejection never publish. A changed batch emits
one settled state event. Capabilities actions include batch.

- **A2h (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Parse IPC_BATCH count and batch[] in protocol.h. Reuse triple parsing with IPC_SETTING. Preserve out on failure. Strict C11 -Wall -Wextra -Werror -pedantic and sanitizers. Fix positional initializers in tests. Exercise bounds, exact slices, unsupported commands, wrong value kinds and invalid suffixes. Keep additions concise.
- **B2h (integrated)** Only tests/ipc/check.py. Add concise headless mixed batches using two clients. Test staged eligibility and late rejection (including failed), stale/wrong target, malformed suffix, rollback including geometry, fullscreen and floating, net cancellation, successful combination and restoration before continuing. Bounded waits. Aim under 65 lines.
- **C2h (integrated)** Only src/ipc/dwlctl.c and tests/ipc/test_ctl.py. Add concise help with syntax, supported operations and limit. Keep generic wire forwarding and server-side validation. Fake-server tests for exact mixed packet, no-op, semantic rejection, invalid syntax, overlong request and one-shot behavior. Run standalone suite.
- **D2h (integrated)** Only tests/ipc/watch.py. Check capabilities, one settled event for effective multi-step profile change, silence on cancellation and late invalid or malformed step, unchanged layout history and restored profile before subsequent checks. Bounded waits. Aim under 45 lines.
- **L2h (integrated)** Implement staged compositor actions, integration, policy, verification, docs and board.

B2h and D2h syntax check and verify expected unsupported baseline using
a temporary git archive export with ~/.local/opt/dwl-m2c/run make -j4
and the same wrapper for headless tests. Lead verifies positive scenarios.

The four returning Gemini Neon High threads started on local develop
`9977f59a0cafb989401052efd48875efce591df9`. Antigravity runs task/A2h
and task/B2h. Antigravity 2 runs task/C2h and task/D2h.

A2h fa5190c landed as c7730c6, B2h f190c39 as 249424f, C2h a52d159
as 6256249 and D2h bc39f15 as c13da60. L2h integrated staging and
commit in dd59fc3. All four threads are settled and available for reuse.

## M2i — Runtime window placement rules

Optional TOML `[[rules]]` array of tables in source order. See
src/config/rules.h. Up to 32 entries. Each requires one or more match
fields (app_id, title, role, output, xclass) AND one or more actions
(floating boolean, tags integer mask 1..2147483647, move_to output name).
All strings 1..127 UTF-8 bytes, no ASCII controls or DEL, strict types.
Match case-sensitive substrings for app_id/title/xclass, exact role and
output. Omitted match fields wildcard, missing metadata never satisfies
a supplied match. Native app_id and role "toplevel", XWayland xclass
and WM_WINDOW_ROLE. Match output against original selected connector.
Last matching action per field overrides compiled placement, preserving
forced float types, transient and scratchpad handling. Missing destination
keeps original placement. Compositor rejects tag bits beyond TAGCOUNT.
Rules affect new mappings only, never re-place on reload or title changes.

- **A2i (integrated)** Only src/config/match.c and tests/config/test_match.c. Implement rule_matches and rules_equal (ordered semantic equality ignoring line, compare all fields explicitly), pure C. No allocations. Strict unit tests with -Isrc/config, C11 warnings as errors, ASan/UBSan. Lead wires tests.
- **B2i (integrated)** Only src/config/rules.c. Implement config_rules_parse. Accept empty array. Reject unknown keys, types, escaped NUL in keys/values, malformed tables, invalid strings, oversized lists, missing matcher or action. Own copied data and retain table line or first field line for runtime checks. Preserve path, report line and actionable diagnostic, leave out unchanged on failure. Use temporary C harness and vendor parser to test. No global mutable state. Lead provides permanent integration tests.
- **C2i (integrated)** Only tests/ipc/test_ctl.py. Add rules and match to standalone CONFIG_SRCS. Compact offline valid and invalid config check cases for rules, all fields, bounds, types, NUL, masks, mixed sections and diagnostics. Syntax check and verify expected unsupported baseline via private archive with prebuilt dwlctl. Lead runs positive suite.
- **D2i (integrated)** Only tests/config/rules.py (new). Bounded private native headless test using foot, follow tests/config/reload.py conventions. Run python3 tests/config/rules.py ./dwl ./dwlctl. Check startup matching on native app_id, title, role and output, mismatch, ordered overrides, floating and tags, successful rules-only reload affects future clients only, invalid reload preserves active rules, omission restores compiled behavior. Use isolated HOME, no host files, bounded cleanup. Aim under 155 lines. Syntax check and verify expected unsupported baseline. Lead runs positive suite.
- **L2i (integrated)** Runtime integration, map-time policy, build, compositor tag validation, XWayland and output verification, docs and board. Dynamic styling and inspect follow in M2j.

Private exports use ~/.local/opt/dwl-m2c/run make -j4 then the same
wrapper for headless tests. Workers own one task each.

The four returning Gemini Neon High threads started on local develop
`c568b98774468f95fea8696dc852701af12addd5`. Antigravity runs task/A2i
and task/B2i. Antigravity 2 runs task/C2i and task/D2i.

A2i 87b8ac2 landed as 7c0b04a, B2i df0b4de as 4c68f2b, C2i deb4b7e
as ae8cc22 and D2i ddac1a5 as ed4cdcd. L2i integrated placement and
cross-output and X11 tests in dc8a7b4. All four threads are settled
and available for reuse.

## M2j — Dynamic borders and rule inspection

Extend [[rules]] with border_color (unfocused) and focus_color (focused).
Exactly "#RRGGBB" as a TOML string, case insensitive hex normalized to
lowercase, opaque. A style-only rule is valid with a matcher. Runtime
placement remains frozen at map time. Style uses current output and
metadata and refreshes on title/app ID/class/role change, monitor move
and reload. Last matching rule wins per field. Resize and urgency retain
priority. Default colors return when an override stops matching.

Read-only `dwlctl inspect CLIENT_ID` sends `v1 inspect ID` with strict
positive decimal mapping ID. Listed in capabilities queries. Locked or
invalid_target for locked session or unknown/unmapped ID. Success has
ok, id (decimal string), placement and style objects. placement.matches
is an ordered array of one-based TOML indexes at mapping time for rules
with placement actions. placement.winners has floating, tags, move_to
indexes, null when absent. style.matches and style.winners likewise
for rules with styling actions now. style.border_color and style.focus_color
are normalized override strings or null. Mixed rules can appear in both.
Lead adds metadata, generation and precedence details.

- **A2j (integrated)** Only src/config/rules.c and tests/config/test_parse.c. Parse new color actions strictly (length-delimited, no embedded NUL), canonicalize and update diagnostics. Add permanent config_parse tests with rollback, mixed and style-only, invalid cases, ownership, omission. Verify via private export make check-unit with ~/.local/opt/dwl-m2c/run. Do not edit match.c.
- **B2j (integrated)** Only src/config/match.c and tests/config/test_match.c. Implement pure rule_trace per src/config/rules.h. Match each rule once via rule_matches, separate phase masks, last winner per supplied field, handle null or oversized inputs safely. Include both color strings in rules_equal. Strict unit tests with index 32, partial overrides, mixed, no matches and equality. Run strict C11 and sanitizers.
- **C2j (integrated)** Only src/ipc/parse.c and tests/ipc/test_parse.c. Parse IPC_INSPECT id, share ID grammar with previous. Preserve existing behavior including unchanged output on errors. Add exact slice, max ID, invalid input and batch rejection tests. Strict C11 and sanitizers. Lead handles CLI and help.
- **D2j (integrated)** Only tests/config/style.py (new). Bounded private native headless test using foot as in rules.py. python3 tests/config/style.py ./dwl ./dwlctl. Verify inspect, precedence, live title change via OSC escape (use synchronized trigger), reload changes style only, invalid rollback, omission, stale ID and unknown ID. Keep code compact. Verify syntax and expected unsupported baseline via private git archive and ~/.local/opt/dwl-m2c/run. Lead runs positive and pixel tests.
- **L2j (integrated)** Runtime integration, metadata, listeners and lifecycle, actual rendering, inspect response, CLI, build, verification, docs and board.

The four returning Gemini Neon High threads started on local develop
`e7459572d80509b1f724c7599b77591403f824bf`. Antigravity runs task/A2j
and task/B2j. Antigravity 2 runs task/C2j and task/D2j.

A2j 1ccd3c7 landed as 9a4b317, B2j 55d5401 as f6b236a, C2j b959580
as d76bccd and D2j 12028d1 as c99a9d9. L2j integrated live styling,
inspection and rendering tests in 14fd501. All four threads are settled
and available for reuse.

## M2k — Per-device keyboard and pointer profiles

Up to 16 [[devices]] tables. Require unique name (exact case-sensitive
1–127 bytes without ASCII controls, or "*" fallback) and at least one
option. Select a whole exact profile ahead of fallback regardless of
order. Unset fields inherit compiled settings. Keyboard layout is one
XKB layout identifier (1–63 ASCII letters, digits, underscore or hyphen),
repeat_rate integer 0–100 Hz and repeat_delay 0–5000 ms. Pointer tap,
natural_scroll and left_handed are booleans. Mixed profiles allowed.
See src/config/devices.h. Offline validation covers syntax and ranges.
The compositor compiles every layout before accepting a candidate.

- **A2k (integrated)** Only src/config/devices.c, src/config/parse.c and tests/config/test_devices.c. Implement config_devices_parse and root dispatch, strict validation with rollback, diagnostics, embedded NUL handling, tests via config_parse. Private export make check-unit with CONFIG_SRC extended by devices.c and add devices to unit loop locally in export. Lead owns Makefile.
- **B2k (integrated)** Only src/config/device_match.c and tests/config/test_device_match.c. Implement device_match and devices_equal with order-independent equality (ignore line), null and oversize safety. Exact wins over fallback, absent name may use fallback. Test edges, all fields, strict C11 and sanitizers.
- **C2k (integrated)** Only src/input_pointers.h and tests/input/test_profiles.c. Header included in dwl.c immediately before createpointer. Provide static void profilepointer(struct libinput_device *device, const struct device_profile *profile) using compiled tap_to_click, natural_scrolling, left_handed defaults for omitted or NULL, supported capabilities only. Log setter failures with wlr_log. Test fake libinput calls and defaults in standalone C11 test. Lead owns tracking, lifetime and calling on attach and reload. No other settings.
- **D2k (integrated)** Only tests/config/devices.py. Bounded private native headless startup, reload and rollback tests like style.py. Run with ./dwl ./dwlctl arguments. config show gains integer device_profiles count. Check changed/no-op incl reorder, unknown valid syntax layout "dwlmissinglayout" rejection at runtime even without keyboards, invalid ranges, atomic gaps rollback, omission. Syntax check and expected negative baseline. Lead runs positive test.
- **L2k (integrated)** Runtime integration, hotplug and reload, keyboard groups, config show, build, verification and docs.

The four returning Gemini Neon High threads started on local develop
`4ae0ce7761fb1a29ef24ed71dc4591648436a31a`. Antigravity runs task/A2k
and task/B2k. Antigravity 2 runs task/C2k and task/D2k.

A2k a9f343d landed as b974992, B2k 13166db as 7efe3d3, C2k 1fa1b03
as c4838bc and D2k 6fec3ae as 8f33d82. L2k integrated backend device
tracking, keyboard groups, config reporting and synthetic keyboard tests
in becac43. All four threads are settled and available for reuse.
L2k updated config query fixtures in e76e77b and preserved keyboard
access between virtual input sessions in c67adbb. All matrix lanes passed.
