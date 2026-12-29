# Engineering decisions

Lead-maintained. Cite the decision ID when proposing changes. Append a superseding entry when the design changes. Record the reason, alternatives, constraints, validation and affected tasks.

| ID | Status | Decision and reason | Revisit when |
| --- | --- | --- | --- |
| D01 | Accepted | Use local develop for integration and main for releases. Independent task worktrees isolate builds and edits. The lead reviews commits before integration. | A remote collaboration workflow is requested |
| D02 | Accepted | Pin wlroots 0.21.0-dev at 9c05a3a using the private prefix in README.md. Preserve the system stable installation. | A tested upstream update or stable 0.21 release is available |
| D03 | Accepted | Retain C and Make, extract incrementally behind tested interfaces. Preserve the native and optional XWayland builds. | Build complexity justifies a separate tooling proposal |
| D04 | Accepted | Preserve composable tags, current/previous views, independent output state and an all-tags profile per PLAN.md M1. | A0 finds ambiguous edge cases requiring clarification |
| D05 | Accepted | Keep production changes out of Wave 0 worker prototypes. The lead promotes reviewed code separately. | After the smoke harness and interface review |
| D06 | Proposed | Use typed actions and stable session IDs as the common interface for bindings, IPC, history and projects. | L1 defines lifetime, validation and event ordering |
| D07 | Superseded by D10 | Evaluate optional SceneFX against the exact wlroots ABI. A plain wlroots path must remain usable. | B0 provides compatibility and fallback evidence |
| D08 | Resolved by D14 | Evaluate TOML parser options. D12 covers the first IPC transport. Preserve compiled defaults, atomic reload and bounded local requests. | C1 and C2 provide dependency, error and security analysis |

## Wave 0 dispositions

- **D09 — Tag policy accepted.** Keep A0 as a test oracle. Promote only mask and history rules first. Use global TAGCOUNT, independent output state, and a single ordinary profile for one tag. Above one tag, all-tags has no primary. Leaving it by toggle selects the lowest remaining bit. Toggle edits the current view in place. Explicit selection saves the prior view and previous swaps both records. Keep the floating-layout ratio guard in the action adapter. Defer gaps. Retire the duplicate world model once production tests cover its cases.
- **D10 — Plain wlroots 0.21.** SceneFX 40c7188 targets 0.20 and has incompatible color and scene APIs. See [B0](docs/design/rendering.md). Keep animation math as reference only. Measure presentation first. An opaque input target above a client can intercept xytonode picking even when visually translucent. Require a pointer passthrough test before dimming, plus lock and capture review before retained visuals.
- **D11 — Adopt C0.** Use make check for default headless coverage and make check-smoke-verify for harness validation. Keep the separate X11 and nested driver for cross-backend integration. Run from clean exports to avoid stale flags and local config.h.

- **D12 — Linux control socket.** Use one request and reply per Unix SOCK_SEQPACKET connection to retain packet boundaries without streaming buffers. Both endpoints check SO_PEERCRED against the effective UID. The server requires a private runtime directory and sets mode 0600. Limit to 16 accepted peers, 1.5 seconds to send a request, 256 bytes in and 65536 bytes out. Drop blocked sends and reject oversized replies as a whole. A failed socket setup leaves the compositor running. This trusts other same-user processes. No client-supplied shell commands. D13 extends this for subscriptions.

- **D13 — State invalidations.** Allow eight subscriptions within the existing 16 peers. Leave capacity for fresh queries. The compositor sends only a ready marker and coalesced state notifications over the same packet transport. No application queue, history or replay. Disconnect blocked writers and close subscriptions on lock. A consumer queries on ready and state and restarts after disconnection. Read-only notifications cannot execute additional requests.

- **D14 — TOML parser selection.** Use tomlc17 R261116 (`bfc5b9cd953daa07d095dc7e893954b2115ee8e0`) for M2 configuration. Its length-delimited API and retained field locations support bounded input and binding diagnostics. Enable UTF-8 checking and keep the MIT notice with any distributed copy. [D2c](docs/design/toml.md) records alternatives, probes and reload constraints. Adding the dependency and implementing the loader remain separate work.

## Decision request template

- Task and affected owners
- Problem and observed evidence
- Proposed interface, callers and lifetime
- Alternatives and compatibility impact
- Tests, failure behavior and rollback
- Lead disposition and integrated commit
