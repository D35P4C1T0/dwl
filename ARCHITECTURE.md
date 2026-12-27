# Architecture and ownership

## Current tree

The compositor is still built from [dwl.c](dwl.c). [client.h](client.h) abstracts native and optional X11 clients. [ime.h](ime.h) handles input methods. [config.def.h](config.def.h) seeds local configuration and refers to C symbols in the compositor. Moving functions across files changes visibility and initialization dependencies.

| Area | Read first | Boundary to preserve |
| --- | --- | --- |
| Server and lifetime | setup, run, cleanup, cleanuplisteners | Event loop owns wlroots objects, listener links and teardown |
| Clients and outputs | mapnotify, unmapnotify, destroynotify, cleanupmon, updatemons | Mapping, lifetime, monitor membership and visibility are distinct |
| Policy | applyrules, view, toggleview, focusclient, arrange, tile | Tiling order and focus history use separate lists |
| Placement | resize, applygeom, transactioncommit, transactionapply, transactiontimeout | Target geometry can precede committed client buffers |
| Rendering | snapshot, rendermon, capturerequest | Retained buffers need explicit release and capture review |
| Input | keybinding, buttonpress, motionnotify, session lock handlers | Lock, inhibitors, exclusive layers and device state take precedence |
| Integration | printstatus, spawn, Makefile, config.mk | Preserve bar output, startup behavior and both build variants |

## Target structure

Proposed paths are future extraction boundaries. Wave 0 workers use only the paths in TASKS.md.

| Owner | Proposed paths | Responsibility |
| --- | --- | --- |
| Lead | src/main.c, server.c, client.c, monitor.c, transaction.c, src/actions/, include/ | Object lifetime, shared contracts, action dispatch, transaction commits |
| A | src/tags.c, src/focus.c, src/layouts/, tests/layouts/ | Pure placement policy, views, groups and navigation |
| B | src/render/, tests/render/ | Scene updates, damage, animation, effects, previews |
| C | src/config/, src/ipc/, tools/dwlctl/, tests/smoke/ | Config parsing, CLI, external messages, test harness |
| Lead with assigned contributors | src/input/, protocols/, build files, session defaults | Input routing, protocol registration, shared integration |

### Intended data flow

1. Input or IPC requests a typed action for stable session IDs. Validate arguments and permissions at dispatch time.
2. Policy changes logical state. A layout computes desired rectangles from a snapshot of constraints. It cannot change focus history implicitly.
3. The compositor resolves IDs, configures clients and handles late commits, cancellation and timeout. No borrowed pointer survives destruction.
4. Rendering consumes committed state and schedules only damaged frames. Animation never drives repeated client configure requests on every frame.
5. Status, history and IPC observe consistent results. Undo records logical changes. Pixels and wlroots pointers never enter persistence.

### Extraction sequence

First establish the smoke test. Next extract a pure helper with no global wlroots dependencies, then tag policy and layout math. Add explicit internal interfaces before moving stateful listeners. Keep a single owner for each global during migration. Build every step with and without XWayland. Update distribution packaging when adding sources. Avoid wholesale renaming and feature changes inside extraction commits.
