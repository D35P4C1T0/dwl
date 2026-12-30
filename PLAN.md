# dwl fork development plan

**Goal** — Make it faster to arrange, find, and recover work than in MangoWM, with predictable behavior across monitors and a desktop that works on first launch. Keep dwl's composable tags. Spend code and dependencies where they improve the experience.

**Status** — M1 complete. M2 in progress. The working tree includes a local wlroots 0.21 port on top of `b5b5638`. All unchecked items below are proposed work. Command names, configuration syntax, and performance budgets are provisional.

## What counts as better

[MangoWM at fbb780e](https://github.com/mangowm/mango/tree/fbb780e37d365128c1dc9685b267fe69826391cd) already advertises independent tag layouts, horizontal and vertical scrolling, groups, scratchpads, draggable and labeled overviews, an app switcher, effects, IPC, and live reload. Treat those as the comparison baseline. Its [build](https://github.com/mangowm/mango/blob/fbb780e37d365128c1dc9685b267fe69826391cd/meson.build) targets wlroots 0.20 and SceneFX 0.5. Verify behavior in running builds before claiming a lead.

Our strongest opportunity is **recoverable window management**. A developer should be able to open a project, rearrange it, undock, undo a mistake, and reconnect without reconstructing the desktop manually.

| Comparison task | Successful outcome | Measure |
| --- | --- | --- |
| First login | Open a terminal, launch a GUI app, find the shortcuts, exit safely | Time, failed commands, external setup steps |
| Find a window among 24 on six tags | Jump to a known window without disturbing the other views | Inputs, time, wrong selections |
| Rearrange a project | Change layout, swap windows, send one to another output, then reverse all three | Actions to restore, exact state match |
| Repeat a project launch | Restore editor, terminals and browser without duplicates, including a slow app | Manual corrections, duplicates, time to usable layout |
| Undock and reconnect | Keep all windows reachable and preserve deliberate changes made while undocked | Lost windows, misplaced windows, corrections |
| Edit a live configuration | Diagnose an invalid binding, fix it, reload, and keep working | Restarts, lost state, diagnostic accuracy |
| Share one project | Private windows stay out of every supported capture path during moves and transitions | Leaked frames, interruptions |

**Release criterion for a comparative claim** — Publish the scenario scripts, configurations, exact revisions, raw results, and known gaps. Require a reproducible win in at least three tasks, including recovery or project launch, with no lost windows, capture leaks, lock bypasses, or crashes. Report ties, regressions, and unsupported cases separately. A missing feature alone does not establish a performance win.

## Starting point and constraints

- [x] Build against [wlroots 0.21.0-dev at 9c05a3a](https://gitlab.freedesktop.org/wlroots/wlroots/-/commit/9c05a3a16c4d7fcd96845a0d396320e13e1f2c77) in a private prefix. Keep the system 0.20 installation intact.
- [x] Compile default and XWayland variants. Smoke-test native Wayland with Foot and idle inhibitor destruction in a nested session. XWayland runtime and physical outputs still need testing.
- [x] Check [community patches](https://codeberg.org/dwl/dwl-patches) against the port. The per-tag patch applied and compiled in isolation. Scratchpads, IPC, gaps, focus, hot reload, monitor restoration, and animations need adaptation.
- [ ] Record the port in its own reviewed commit before feature work. Keep Codeberg as `upstream`, review both `main` and `wlroots-next`, and upgrade the pinned wlroots revision independently of feature changes.
- [ ] Keep C and Make initially. Introduce translation units with explicit ownership as features land. Preserve license notices, attribution, and patch provenance.

Current entry points in [dwl.c](dwl.c) are `view` / `toggleview`, `arrange` / `tile`, `focusclient`, `placement`, `updatemons`, `printstatus`, and the transaction functions. The global client and focus lists have different orderings. Layout changes must never reorder focus history accidentally. [config.def.h](config.def.h) seeds a local `config.h` only when absent. Never overwrite local customizations.

## Milestones

Each milestone should leave a usable compositor. Ship features in small changes with tests, a documented way to disable them, and updated defaults and manual pages.

### M0 — Establish a working desktop and test baseline

- [ ] Add isolated build and smoke-test targets for headless Pixman and nested Wayland. Use a private runtime directory, bounded timeouts, an explicit parent socket, and cleanup on failure. Never replace the host session.
- [ ] Add CI for normal and XWayland builds, warnings, ASan/UBSan, and packaging. Verify the linked wlroots version and run a real X11 client in the XWayland job.
- [ ] Fix first launch. The current Alt+P runs missing `wmenu-run` on this machine. Honor explicit overrides, detect available launchers such as Wofi or Tofi, and show actionable errors. Keep Alt+Shift+Enter for Foot. Provide shortcut help and a visible exit action.
- [ ] Supply an optional session profile with wallpaper, a tag bar, notifications, idle locking, and portal setup. Document dependencies and avoid duplicate services when nested. Allow a bare session.
- [ ] Capture baseline timings and memory for this fork and MangoWM before tuning.

**Exit test** — From a clean checkout, build both variants, open two clients, switch tags, close them, and exit with no orphan processes. A missing optional helper must leave a usable desktop.

### M1 — Make everyday tiling predictable

Completed on local develop. See [M1 verification](TESTING.md#m1-focus-precedence) for coverage and remaining hardware checks.

- [x] Give each output independent settings per tag for layout pair, active layout, master ratio/count, gaps, and last focus. Add smart gaps and borders, centered master, and adjustable stack weights.
- [x] Implement directional focus and swap with deterministic geometry scoring, explicit monitor crossing, and configurable wrapping. Add pointer adjustment of splits and a drop preview for tiled drag and drop.
- [x] Add keyboard resize mode.
- [x] Add named scratchpads outside the public tag mask, sticky windows, minimize/restore and maximize/restore.
- [x] Add general run-or-raise, always-on-top for picture-in-picture and optional terminal swallowing. Verify scratchpad focus and geometry restoration across outputs.
- [x] Define fullscreen, modal dialog, lock, and exclusive layer precedence. A scratchpad or focus shortcut must never cross the lock surface.

**Tag contract** — A single tag owns its preferences. When multiple tags are visible, retain the current primary tag while visible, otherwise choose the lowest selected bit. Use a separate all-tags profile. Normalize masks with `TAGMASK` before comparison. Never shift by a negative count or use a sentinel as an array index. Preserve the previous mask and primary tag for Alt+Tab. Render each multi-tag client once.

**Exit test** — Exercise single, combined, all, and previous views on two outputs, including tag 31. Change one tag's layout, close its focused window while hidden, then return. Other tags retain their settings and focus resolves to a live client.

### M2 — Put every action behind one interface

- [x] Give managed mappings and outputs stable session IDs. Share typed directional focus and swap between bindings and IPC.
- [ ] Extend typed dispatch to remaining actions, gestures, rules and the command palette. Separate model changes from rendering and emit events after committed changes.
- [x] Add `dwlctl` and a versioned local Unix socket under `XDG_RUNTIME_DIR`. Start with JSON queries for clients, outputs, tags, bindings, and capabilities. Preserve stdout status for existing bars.
- [x] Add targeted tag selection and live state notifications.
- [x] Share layout, gap, floating, fullscreen and tiled resize operations between keyboard controls and `dwlctl`.
- [x] Apply atomic batches of up to eight layout, gap, floating, fullscreen and tiled resize operations through `dwlctl batch`.
- [x] Restrict socket access to its owner, validate peer credentials and payloads, bound requests and disconnect idle peers. Reject stale IDs and unsafe commands while locked. Avoid arbitrary shell evaluation over IPC.
- [x] Bound subscription queues and disconnect stalled subscribers.
- [x] Load TOML gap settings from `$XDG_CONFIG_HOME/dwl/config.toml` with the standard home fallback. Keep compiled defaults, validate offline with `dwlctl config check` and apply with `dwlctl reload`. See D14 for parser selection.
- [x] Watch the configuration file with `dwl -w`, handle atomic replacement and report active settings with `dwlctl config show`.
- [x] Parse and validate a complete candidate before applying it. Report file, line, field, conflicting binding, and suggested correction. Roll back failed changes. Never rerun startup commands implicitly.
- [x] Apply ordered TOML placement rules matching app ID, title, role, output and XWayland class at map time.
- [x] Apply live border colors independently of initial placement. Explain matching rules and precedence through `dwlctl inspect`.
- [x] Apply per-device pointer settings, keyboard layouts and repeat profiles on hotplug and reload.

**Exit test** — Perform the same swap by keyboard and IPC and compare the resulting state. Invalid reloads, disconnected subscribers, and malformed messages must leave the session responsive and unchanged.

### M3 — Make workspace changes reversible

- [ ] Record bounded undo/redo history for user actions. Combine a whole drag, repeated resize, or IPC batch into one entry. Store logical state and stable IDs, never pointers, pixels, or application contents.
- [ ] Restore tag masks, output assignments, tiling order, group membership, ratios, scroll position, floating rectangles, and focus. Skip closed clients, preserve new clients, and resolve missing outputs safely. New edits invalidate redo.
- [ ] Remember output profiles by connector and available display identity. Handle identical monitors and changed scale, rotation, or usable area. Track deliberate moves while unplugged so reconnect never steals those clients.
- [ ] Add named project definitions with working directories, launch argument lists, placement rules, and saved layouts. Match existing clients first, correlate launches where possible, and expose ambiguous matches. Provide dry-run, retry, and cancellation.
- [ ] Persist versioned session metadata atomically with private permissions. Restore only explicitly opted-in applications. Never claim to recover unsaved application contents or execute commands taken from untrusted project directories.

**Exit test** — Undo a cross-monitor rearrangement after one client closes. Reopen a project twice, unplug a display, move one displaced window manually, and reconnect. Verify exact placement of surviving clients, no duplicates, and no lost manual changes.

### M4 — Add spatial layouts without giving up tags

- [ ] Extract layout calculation into functions that accept ordered client IDs, constraints, and usable output rectangles, then return target rectangles. Feed results through existing configure transactions.
- [ ] Add horizontal and vertical scrolling columns, width presets, stacking, tabbed groups, consume/expel actions, and per-view viewport memory. New columns preserve existing widths. Clip rendering and hit testing together.
- [ ] Add BSP/dwindle splits, user-defined snapping zones, and floating edge previews. Preserve floating geometry when switching layouts. Define membership for multi-tag windows and deterministic insertion when returning to a saved layout.
- [ ] Add MRU switching with previews and cancel-to-original-focus. Preserve the current previous-tag binding unless explicitly remapped.

**Exit test** — Switch between scrolling, master-stack, floating, and monocle with 20 windows, transient dialogs, and fractional scaling. No unreachable clients, pointer hits on clipped windows, or unintended resizes of existing columns.

### M5 — Make navigation and motion feel coherent

- [ ] Build a searchable action palette and shortcut sheet from the action registry. Add stable keyboard hints for focus, move, swap, and close.
- [ ] Build an overview of occupied tags with selectable previews and cross-tag drag and drop. Start with snapshots, then update visible previews within a frame budget. Cancel restores focus and viewport. Dismiss overlays immediately on lock.
- [ ] Add touchpad swipe and pinch gestures, optional hot corners, and configurable input modes. Respect shortcut inhibitors, pointer constraints, and application gestures.
- [ ] Animate committed geometry changes using presentation time. Support interruption, reverse motion, reduced motion, and a zero-duration path. Release retained buffers promptly. Never animate through a lock or expose private snapshots.
- [ ] Add opacity, dimming, borders, gradients, shadows, rounded corners, and optional blur. Prototype SceneFX against the pinned wlroots ABI first. Keep a plain wlroots renderer available. Support static and animated wallpapers via helpers.

**Exit test** — Navigate the overview by keyboard alone, drag a client between tags, interrupt a transition, lock mid-animation, and resume. Verify correct focus, no stale buffers, and no idle animation loop.

### M6 — Finish desktop integration, privacy, and gaming

- [ ] Audit capture paths before promising privacy. Cover output and toplevel capture, screencopy, export-dmabuf, portals, overview thumbnails, animations, and XWayland. Define whether each path can redact, must refuse capture, or remains unsupported. Fail closed when protection is enabled.
- [ ] Add window exclusion rules, project sharing, and optional notification suppression. Test using marked synthetic frames and inspect captured output across transitions. Document the threat model and limits of same-user access.
- [ ] Add per-game fullscreen profiles, adaptive sync, tearing where supported, shortcut inhibition, and effects bypass. Restore prior output settings on exit or crash. Measure direct scanout and latency on real hardware.
- [ ] Test fractional scaling, XWayland sharpness, mixed refresh rates, IME popups and text input, touch/tablet input, clipboard, drag and drop, screen locking, suspend/resume, GPU resets, and output power management. Track protocol gaps by affected application.
- [ ] Provide a documented desktop session, sample minimal and full configurations, a migration guide from stock dwl and MangoWM, troubleshooting, and a rollback procedure.

**Exit test** — Complete the comparison suite on real hardware. Publish the tested versions and limitations. Do not mark a hardware-dependent check as passing based on nested results.

## Engineering and validation

### Ownership and dependencies

| Area | Owns | Dependency |
| --- | --- | --- |
| Core and input | wlroots object lifetimes, seat, focus, locks, output discovery | M0 |
| State and layouts | Tags, client IDs, placement, groups, geometry, visibility | M1, extended in M4 |
| Actions and config | Validation, dispatch, bindings, diagnostics, reload | M1 |
| IPC and tools | Versioned queries, events, CLI, external bar integration | Action registry |
| History and projects | Reversible operations, matching, persistence, reconnect | Stable IDs and actions |
| Scene and effects | Transactions, snapshots, clipping, previews, capture policy | Existing renderer and layout results |

Extract one subsystem at a time. Keep wlroots listeners on the Wayland event loop. Keep layout math testable without a compositor. Give each listener, timer, subprocess, and retained buffer one owner and a teardown path. Introduce privacy labels before adding preview caches. Recheck upstream fixes when replacing existing code.

### Repeatable tests

- **Every change** — Build both variants from clean trees, run unit tests and a headless client lifecycle, check warnings and sanitizers, and run `git diff --check`. Add regressions for every fixed crash.
- **State tests** — Generate seeded sequences of tag, map, unmap, swap, output, and undo actions. Assert one owner per client, valid focus, nonempty view masks, and no dangling IDs. Save the minimal failing sequence.
- **Integration tests** — Include slow and non-acknowledging clients, popups, multiple inhibitors per surface, output removal during transactions, invalid reloads, lock/unlock, and repeated nested startup/shutdown. Test actual input delivery alongside screenshots.
- **Release tests** — Run a long session with repeated client churn and hotplug. Check memory after warm-up, open descriptors, retained buffers, child processes, and lock behavior. Test Intel/AMD/NVIDIA where available and publish untested combinations.

### Benchmark protocol

1. Pin both compositor revisions and their supported dependencies. Record CPU, GPU, drivers, kernel, power profile, output mode, scale, and client versions. Recheck against current MangoWM before release.
2. Compare defaults and equivalent configurations separately. Match helpers, effects, and workloads. Use nested runs for reproducibility and direct DRM runs for presentation, VRR, and latency measurements.
3. Replay identical workloads with 1, 10, and 40 clients. Alternate test order, warm up, run at least five repetitions, and retain raw samples. Use enough frames for meaningful p95 and p99 values.
4. Record startup to first usable frame, idle CPU and wakeups, proportional memory, action-to-presentation latency, missed refreshes, and recovery accuracy. Distinguish software presentation timing from physical input-to-photon latency.
5. Initial targets on the reference machine are zero continuous redraws on a static desktop, no sustained resource growth after churn, and under 1% missed refreshes during a repeatable scrolling workload. Flag a reproducible regression above 5% in p95 latency or memory against the previous fork release. Calibrate after M0 and document any changes.

## First implementation queue

1. Review and isolate the wlroots port. Reproduce the build from the documented prefix and verify XWayland at runtime.
2. Add `make check` with headless startup, a real client, clean shutdown, and a timeout. Record the first benchmark results.
3. Fix launcher discovery and missing-command feedback. Document working defaults for a fresh login and an existing local `config.h`.
4. Implement per-tag state with tests before adding layouts. Review the [per-tag patch](https://codeberg.org/dwl/dwl-patches/src/branch/main/patches/pertag) carefully. Its all-tags comparisons mix raw and masked values, and its primary-tag shift needs a zero guard.
5. Add configurable gaps, directional focus and swap, then named scratchpads. Run the first-login and rearrangement scenarios after each change.

## Design references

- [MangoWM source and docs](https://github.com/mangowm/mango) and [dwl patches](https://codeberg.org/dwl/dwl-patches) for comparison and implementation research.
- [Niri](https://github.com/niri-wm/niri) for scrolling, overview, and capture rules. [i3](https://i3wm.org/docs/userguide.html) and [Sway IPC](https://man.archlinux.org/man/sway-ipc.7.en) for groups, modes, and command semantics.
- [Emacs Winner Mode](https://doc.emacsen.de/30.2/fun/winner-mode.html) for layout history, [Hammerspoon hints](https://www.hammerspoon.org/docs/hs.hints.html) for keyboard selection, and [FancyZones](https://learn.microsoft.com/en-us/windows/powertoys/fancyzones) for drag targets.

## M7 — Launch the dwl website on GitHub Pages

- [ ] Use [Franca’s landing page](https://d35p4c1t0.github.io/Franca/) as the design reference. Adapt its bold headline, numbered feature examples, and full-size screenshots to dwl. Open with “Keep the tags. Skip the restart.” and a direct link to installation instructions.
- [ ] Show real dwl sessions. Demonstrate switching between per-tag layouts, remapping a shortcut without restarting, and moving a window with `dwlctl`. Pair each example with the keys or command a visitor can try.
- [ ] Publish the responsive site on GitHub Pages after M6. Link to installation, configuration, migration from upstream dwl, and the source. Update the README and GitHub repository homepage to point to the live site.

**Exit test** — Open the published site on desktop and mobile. Verify screenshots and links load under the GitHub Pages project path. Using only the keyboard, reach the installation guide and find a working shortcut example.
