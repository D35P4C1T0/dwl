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
| D07 | Open | Evaluate optional SceneFX against the exact wlroots ABI. A plain wlroots path must remain usable. | B0 provides compatibility and fallback evidence |
| D08 | Open | Evaluate TOML parser options and IPC transport details. Preserve compiled defaults, atomic reload and bounded local requests. | C1 and C2 provide dependency, error and security analysis |

## Decision request template

- Task and affected owners
- Problem and observed evidence
- Proposed interface, callers and lifetime
- Alternatives and compatibility impact
- Tests, failure behavior and rollback
- Lead disposition and integrated commit
