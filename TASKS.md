# Assignment board

Lead-maintained. **Ready** means assignable once. Active means claimed. Review means a reachable commit was returned. Integrated means reproduced and accepted on develop. Planned cards need a write scope and acceptance tests from the lead before assignment.

## Wave 0 — Ready in parallel

| ID | Owner | Status | Deliverable | Branch / base / result |
| --- | --- | --- | --- | --- |
| L0 | Codex lead | Ready | Baseline verification and extraction boundaries | develop / port 5762028, plan 41d2bf5 |
| A0 | Gemini A | Ready | Executable tag semantics | Unclaimed |
| B0 | Gemini B | Ready | Renderer audit and timing prototype | Unclaimed |
| C0 | Gemini C | Ready | Reproducible client smoke test | Unclaimed |

Use the local develop commit containing this board as the initial worker base. Record each exact SHA at launch. All three workers may read the entire tree. The following write scopes are disjoint.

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

## Subsequent waves — Planned

These are scheduling groups. [PLAN.md](PLAN.md) defines feature acceptance. The lead expands each item into a small card before work begins. Split items further when they span independent reviews.

| Wave | Lead | A · Window management | B · Rendering | C · Infrastructure |
| --- | --- | --- | --- | --- |
| 1 | L1 extraction, IDs and action contracts | A1 integrate tag state, then gaps and directional actions | B1 damage-aware dimming, timing and borders | C1 CI and X11 tests, then config validation |
| 2 | L2 transactions and integration profiling | A2 scratchpads, scrolling and split layouts | B2 motion, corners, effects fallback | C2 reload, socket, subscriptions and dwlctl |
| 3 | L3 undo/redo and state reconciliation | A3 groups, swallowing and snapping | B3 overview, previews and effects | C3 command palette, hints and gestures |
| 4 | L4 persistent sessions and monitor recovery | A4 projects and rules | B4 privacy, gaming and performance | C4 session integration, benchmarks and migration |

Before Wave 1, schedule the M0 launcher and first-login work with the lead. Require stable IDs before history or IPC, committed geometry before moving previews, and a capture policy before caching thumbnails. Assign a separate reviewer for risky rendering, locking, input and IPC changes.
