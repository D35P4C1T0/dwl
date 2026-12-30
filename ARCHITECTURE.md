# Architecture and ownership

## Current tree

[dwl.c](dwl.c) owns wlroots integration. The first extracted modules are [master width](src/layouts/master.c), [view history](src/tags.c), and [presentation statistics](src/render/pacing.c). [client.h](client.h) abstracts native and optional X11 clients. [ime.h](ime.h) handles input methods. [config.def.h](config.def.h) seeds local configuration and refers to C symbols in the compositor. Moving functions across files changes visibility and initialization dependencies.

| Area | Read first | Boundary to preserve |
| --- | --- | --- |
| Server and lifetime | setup, run, cleanup, cleanuplisteners | Event loop owns wlroots objects, listener links and teardown |
| Clients and outputs | mapnotify, unmapnotify, destroynotify, cleanupmon, updatemons | Mapping, lifetime, monitor membership and visibility are distinct |
| Policy | placement, view, toggleview, focusclient, arrange, tile | Tiling order and focus history use separate lists |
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

## L0 dependency and lifetime map

- Include order matters. `util.h` contains definitions as well as declarations. `dwl.c` declares local types, callbacks and globals before including `config.h`, whose tables take callback addresses. `client.h` and `ime.h` follow and use those definitions. New pure translation units should include none of these implementation headers. Keep the config tables and callback adapters in one translation unit until their linkage is explicit.
- A managed map adds separate tiling and focus links. Unmap clears grabs and focus, removes links and monitor membership, destroys the foreign handle and capture/scene trees, and resets serials. The client can remap before final destruction. Invalidate saved focus references on unmap. Never attach policy state to retained scene buffers.
- Unmap can leave a snapshot in the transaction's ghost array. Transaction application destroys those nodes, advances late serials, updates visibility and geometry, then recomputes pointer focus and idle inhibition. A visual transition needs separate ownership if it outlives this boundary.
- Output destruction clears virtual pointer mappings, destroys the scene output before layer surfaces, and unlinks listeners. Do not retain Monitor pointers in history. At shutdown keep the existing listener, XWayland, client, helper, keyboard/IME, backend, timer, display and scene teardown ordering. Backend teardown must precede seat destruction and the scene must outlive monitor cleanup.

### First extraction (completed in b2935fd)

After C0, move only the master width calculation from `tile` into a pure `int master_width(int width, int count, int nmaster, float mfact)` helper. For a nonempty layout preserve full width when count is at most nmaster, zero for no master and otherwise the existing float multiplication and roundf. Test odd widths, half pixels, and zero, equal and excess master counts. Leave filtering and resize calls in place. The next row depends on the height actually accepted by resize after size constraints. Precomputing every row would change behavior.

## L1 action and identity contract

One monotonically increasing uint64_t sequence identifies outputs and managed client mappings within the process. Zero is invalid. A remap or reconnect receives a fresh ID. Disabling an existing output retains its identity. Never persist these IDs across compositor restarts. Keep Client's leading type, monitor and scene fields aligned with LayerSurface. Use debug logs for lifecycle diagnostics and leave stdout bar records unchanged.

For future external actions, resolve explicit target IDs on the event loop against the live clients and mons lists immediately before mutation. Reject zero, unknown, wrong-kind, unmapped, disabled or stale targets. Never redirect a stale action to the newly focused client. Check session lock, exclusive layer and fullscreen policy at execution, including repeat and delayed actions. Validate argument type, finite numeric ranges, mask and layout bounds before mutation. Previous view is an explicit action, never an invalid mask coerced to zero. Return changed, unchanged or an error. Rejected actions produce no history, side effects or success events. Emit accepted state changes after transaction application. Keep external commands separate from trusted local spawn bindings.

## M2 control interface

The Wayland event loop owns the listener, peer descriptors and deadlines.
Each packet contains ASCII tokens separated by one space, for example
`v1 clients` or `v1 swap 42 right`, without a newline or NUL. The server
parses the complete packet before calling the compositor adapter. It replies
with one UTF-8 JSON object beginning with `{"ok":true,` or `{"ok":false,`.
The CLI checks this prefix and adds a newline. See D12 for bounds.

Client and output IDs are strings. Client and tag records refer to an output
by its ID. Query results mix live model state with applied client geometry.
The pending flag covers scheduled and waiting transactions. Directional
dispatch compares the caller's ID with the live focused mapping, checks
input ownership and layout policy, then selects the neighbor synchronously.
No requests retain client pointers. Bindings expose key names, modifier
masks, modes and action names without arguments or spawn commands.

M2b adds `v1 view OUTPUT_ID MASK` using the selected output and the same
changeview function as keybindings. Reject zero and unknown mask bits
before tag normalization so that a malformed request cannot select the
previous view. Recheck the target and input ownership at dispatch.

M2c uses the same output and input guards for `v1 toggleview OUTPUT_ID MASK`
and `v1 previous OUTPUT_ID`. Toggle validates every bit before XOR and
preserves the previous view. Only the explicit previous request can pass
a zero mask to changeview over IPC. Equal view records return unchanged.

For `v1 subscribe` the ready packet replaces the one-shot reply. The
server removes the request timer and retains the fd watcher for hangups
and unexpected input. On status, metadata, output or transaction changes,
schedule one idle callback if subscribers exist. If geometry is pending,
transaction application schedules the next attempt. Events are refresh
hints and may repeat or combine. Requery on ready and state. A later
change can start another transaction before a query reaches the server.

## M2d runtime configuration

The compositor and offline checker share [config_load](src/config/load.c).
The reader opens a regular file nonblocking and checks the 256 KiB limit
both before and during the read. The parser validates a fresh copy of the
compiled defaults. Its result owns all values, including shortcut names.
The TOML tree and
input buffer are freed before the caller receives the candidate.

At startup, missing or invalid input preserves the compiled settings.
A running compositor accepts only the exact packet `v1 reload`. It checks
lock and input ownership before opening its own configuration. Failed
loads return `error: config` with a path, line (zero if unavailable) and
message. An identical candidate returns `changed: false`. Neither case
schedules layout work. Gaps, shortcuts and rules change together, preserving each
profile's gap toggle. Gap changes arrange enabled outputs. Any change
follows the usual settled notification path. This operation never calls startup
or applies hardware changes.

## M2e watch lifecycle

With `-w`, the compositor resolves the configuration path and snapshots
metadata before the startup read. One Wayland timer samples the path every
250 ms, following symlinks. Device, inode, size and nanosecond modification
and status change timestamps identify a version. A missing or nonregular
target clears the sample. Two matching samples of a new version trigger a
load, with another stat before applying it to catch a concurrent save.
No file descriptor remains open between samples.

The timer skips file access while control actions are blocked. Explicit
reload bypasses the settling delay but shares validation, policy and
transaction handling. A failed timer setup or rearm leaves manual reload
available. Cleanup removes the timer before display destruction.
The read-only `v1 config show` request reports the live timer and global
gap values without reading the file. Lock denial precedes the query.

## M2f runtime shortcuts

The offline checker and compositor normalize modifier order and key names
before checking conflicts. The compositor resolves all XKB names before
publishing a replacement table. Equivalent mappings in a different order
leave the active table and its generation unchanged. Keyboard repeat stops
if the generation changed since the press. Previous view and gap toggles
run once per press.

Resize bindings take priority over runtime shortcuts, then compiled keys
and layout shortcuts. The bindings query hides overridden normal entries.
Only the fixed action table can dispatch a runtime shortcut.

## M2g profile and window actions

A `SettingAction` holds a kind, session ID and typed value. The v1 parser
checks each value against the command grammar. The compositor checks
control ownership before resolving the ID against the selected output or
focused mapping. A mismatched ID returns `invalid_target`. An input grab,
interactive resize or disallowed window operation returns `blocked`.
Lock denial takes precedence over both.

Compiled layout bindings can supply a custom callback directly to
`stagelayout`. IPC maps named layouts to local callbacks and uses the
same profile slots. Keyboard resize mode owns its rollback snapshot and
shares `stageresize` with one-shot IPC resize. Explicit settings that
already match, and resize steps at a limit, skip scheduling. Accepted
changes publish through the existing settled status path.

## M2h atomic settings batches

One v1 packet carries up to eight `SettingAction` records. The same
parser handles individual settings and batch entries. Syntax failure
discards the packet. Only profile and window settings are eligible.
Focus, swaps, tag changes, subscriptions and external side effects such
as configuration reloads remain separate.

The event loop stages changes on a stack copy of the active tag profile,
floating and fullscreen flags, and row weight. Layout pointers refer only
to compiled layouts. Every operation checks its ID and uses the staged
values for layout and window eligibility. A rejection discards this
copy before any configure, arrangement or status publication.

The final comparison includes the current and previous layouts in logical
order. A changed batch installs the candidate and arranges once, using
the fullscreen setter when needed. The existing transaction publishes a
settled update. Clients still acknowledge configure requests asynchronously.

## M2i ordered placement rules

The parser copies bounded rule strings and stores a line for diagnostics.
The compositor validates each mask against TAGMASK before changing any
active setting. Equality compares fields in order and ignores locations.
A rules-only reload invalidates subscribers without arranging outputs.

The initial XDG configure uses a temporary placement for scale and tiled
hints. Mapping resolves the current metadata again. Only that second
result sets floating state, tags and output. Compiled matches retain
their original tag union and monitor selection. Each matching runtime
rule replaces only its supplied fields. Match predicates always see the
original selected output. The last requested destination is resolved
against enabled outputs before setmon. Swallowing is considered only
when no tag mask was assigned.

Native app IDs and XWayland classes occupy separate fields, even though
the clients query displays the X11 class as app_id for compatibility.
Missing metadata stays absent during matching. Transients, scratchpads
and unmanaged surfaces keep their dedicated mapping paths.

## M2j border styling and inspection

The pure rule_trace matcher records separate placement and style masks
and the last matching index for each supplied action. Mapping stores
placement indexes, matched field bits and the rule generation on the
client. This snapshot owns no pointers into reloadable configuration.
A remap starts a fresh snapshot. Dedicated placement paths have no
ordinary TOML placement matches.

Painting and inspection resolve styles against current metadata and
the client's monitor. Focus transitions pass the intended focus state
explicitly because the focus pointer changes during the transition.
A semantic rule change advances the generation and repaints managed
clients without replaying placement. Resize and urgency take priority.
Inspection reports configured overrides even when borders are hidden.

## M2k device profiles

Profiles use unique names with a whole-profile wildcard fallback.
Equality ignores table order and diagnostic lines. The compositor
precompiles all requested XKB layouts before publishing a changed
configuration. It retains keymap references for hotplug. A failed
compile releases the candidate maps and preserves the active set.
After validation, libinput settings are best effort on supported devices.

Each tracked backend device owns a destroy listener. Keyboards sharing
a layout identifier and repeat settings share a wlroots keyboard group.
The compiled group stays available for fallback. Regrouping disarms
the old repeat timer and empty custom groups are destroyed. A keyboard
unplug updates the seat capabilities and selects a surviving group if
needed. Physical groups participate in input method grabs. Virtual
keyboards keep separate groups outside profile matching. The unlocked
config query serializes names and selected profiles without device pointers.
