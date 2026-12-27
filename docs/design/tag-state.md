# Per-Output Tag State Design (A0)

Status: Wave 0 design and standalone verified prototype (`prototypes/tags/`).
References: [PLAN.md](../../PLAN.md) (M1 Tag contract), [DECISIONS.md](../../DECISIONS.md) (D04, D05, D06), [ARCHITECTURE.md](../../ARCHITECTURE.md).
Baseline traced: `dwl.c` and `config.def.h` at local `develop` (`c1d3dde`).

## 1. Trace of Current `dwl.c` Tag, Layout, Focus, and Monitor Behavior

### 1.1 Data Structures and Global Lists

| Symbol | Location | Current State Held |
| --- | --- | --- |
| `TAGCOUNT`, `TAGMASK` | `config.def.h:18`, `dwl.c:84` | `TAGCOUNT` defaults to `9` (must be `<= 31`). `TAGMASK` is `((1u << TAGCOUNT) - 1)`. |
| `VISIBLEON(C, M)` | `dwl.c:83` | `((M) && (C)->mon == (M) && ((C)->tags & (M)->tagset[(M)->seltags]))`. |
| `Monitor` | `dwl.c:207-230` | Holds `const Layout *lt[2]`, `unsigned int sellt`, `unsigned int seltags`, `uint32_t tagset[2]`, `float mfact`, `int nmaster`, `char ltsymbol[16]`. All layout settings are **monitor-wide**, not per-tag. |
| `Client` | `dwl.c:116-163` | Holds `Monitor *mon`, `uint32_t tags`, `int isfloating`, `int isurgent`, `int isfullscreen`, plus `struct wl_list link` (tiling order) and `struct wl_list flink` (MRU focus order). |
| `clients`, `fstack` | `dwl.c:428-429` | Global intrusive lists across all outputs. `clients` stores tiling order (head-inserted on map, reordered by `zoom`); `fstack` stores MRU focus order (head-inserted on map and `focusclient`). |
| `selmon`, `focused_client` | `dwl.c:462`, `dwl.c:410` | Active output pointer and currently focused managed client pointer. |

### 1.2 Control-Flow Trace

1. **Monitor creation (`createmon`, `dwl.c:1260-1325`)**:
   - Initializes `m->tagset[0] = m->tagset[1] = 1` (tag 0 active, previous equals current) and `m->seltags = 0`, `m->sellt = 0`.
   - Applies the first matching `MonitorRule` for `mfact`, `nmaster`, `lt[0]`, `lt[1]`, and `ltsymbol`.
2. **View switching (`view`, `dwl.c:3669-3679`)**:
   - Returns early if `!selmon` or `(arg->ui & TAGMASK) == selmon->tagset[selmon->seltags]`.
   - Toggles `selmon->seltags ^= 1`. If `arg->ui & TAGMASK` is nonzero, writes `selmon->tagset[selmon->seltags] = arg->ui & TAGMASK`.
   - Calls `focusclient(focustop(selmon), NULL, 1)`, `arrange(selmon)`, `printstatus()`.
   - **Observed bug**: if `arg->ui` is nonzero but contains **only out-of-range bits** (e.g., `1u << 9` on a 9-tag build), `(arg->ui & TAGMASK)` is `0`, which differs from the active nonzero tagset. `view()` falls through and toggles `seltags ^= 1`, silently executing Alt+Tab instead of rejecting the invalid mask.
3. **Combined views (`toggleview`, `dwl.c:3337-3347`)**:
   - Computes `newtagset = selmon->tagset[selmon->seltags] ^ (arg->ui & TAGMASK)`. Rejects `0` (empty view).
   - Mutates `tagset[seltags]` **in place** without altering the previous view slot `tagset[seltags ^ 1]`.
   - Calls `focusclient(focustop(selmon), NULL, 1)`, `arrange(selmon)`, `printstatus()`.
4. **Client tag assignment (`tag`, `dwl.c:3252-3262`; `toggletag`, `dwl.c:3323-3334`)**:
   - `tag`: operates on `focustop(selmon)`. Rejects `(arg->ui & TAGMASK) == 0`. Sets `sel->tags = arg->ui & TAGMASK`.
   - `toggletag`: computes `newtags = sel->tags ^ (arg->ui & TAGMASK)`. Rejects `0` so a client can never become tagless. Sets `sel->tags = newtags`.
   - Both re-run `focusclient(focustop(selmon), NULL, 1)`, `arrange(selmon)`, `printstatus()`.
5. **Layout settings (`setlayout`, `dwl.c:2846-2857`; `setmfact`, `dwl.c:2861-2872`; `incnmaster`, `dwl.c:1881-1887`)**:
   - `setlayout`: toggles `sellt ^= 1` when `arg == NULL`, `arg->v == NULL`, or `arg->v != lt[sellt]`; writes `lt[sellt] = arg->v` when provided; updates `ltsymbol`, arranges, prints status.
   - `setmfact`: requires `lt[sellt]->arrange != NULL`. Decodes `arg->f < 1.0f` as relative delta and `>= 1.0f` as absolute `arg->f - 1.0f`. Rejects `f < 0.1 || f > 0.9` (note: does not explicitly guard against `NaN`, which passes `< 0.1 || > 0.9` as false).
   - `incnmaster`: computes `MAX(selmon->nmaster + arg->i, 0)` (signed addition without overflow guard).
   - All three mutate `selmon` directly, so changing tag 2's layout or `mfact` alters every other tag on that output.
6. **Focus and client lifecycle (`mapnotify`, `applyrules`, `setmon`, `focusclient`, `focustop`, `focusstack`, `focusmon`, `unmapnotify`, `destroynotify`)**:
   - `mapnotify` (`dwl.c:2079-2166`): inserts client at head of `clients` and `fstack`, assigns tags/monitor via parent (`p->mon`, `p->tags`) or `applyrules` (`dwl.c:598-625`), which calls `setmon(c, mon, newtags)`.
   - `setmon` (`dwl.c:2875-2896`): if `newtags == 0`, assigns `m->tagset[m->seltags]`. Calls `focusclient(focustop(selmon), NULL, 1)`. `tagmon` (`dwl.c:3265-3271`) moves `focustop(selmon)` to `dirtomon(arg->i)` with `newtags = 0`.
   - `focustop` (`dwl.c:1818-1834`): scans `fstack` for the topmost visible fullscreen client `fs`, then returns the first visible client on `m` matching `!fs || c == fs || client_get_parent(c) == fs`. No per-tag focus memory exists; focusing a multi-tag client on tag 2 lifts it above tag 1's previous focus in global `fstack`.
   - `focusclient` (`dwl.c:1696-1772`): obeys `locked` and exclusive layer-shell focus; moves `c` to head of `fstack`, sets `selmon = c->mon`, clears `isurgent`, updates borders/activation/keyboard focus, calls `printstatus()`. Never touches `clients` (tiling order).
   - `focusstack` (`dwl.c:1789-1812`): walks `clients` (tiling order) from `focustop(selmon)` skipping non-`VISIBLEON` clients.
   - `unmapnotify` (`dwl.c:3461-3506`): snapshots ghost, removes `c` from `clients`, calls `setmon(c, NULL, 0)` (which rearranges `oldmon` and refocuses `focustop(selmon)`), removes `c` from `fstack`, destroys scene nodes. `destroynotify` (`dwl.c:1605-1635`) unlinks listeners and frees `c`.
7. **Layout arrangement and status (`arrange`, `tile`, `monocle`, `printstatus`)**:
   - `arrange` (`dwl.c:628-648`): iterates `clients`, suspends invisible clients not under active image capture, refreshes `ltsymbol`, calls `lt[sellt]->arrange(m)`, schedules a transaction.
   - `tile` (`dwl.c:3273-3302`) and `monocle` (`dwl.c:2187-2203`): iterate `clients` once, filtering by `VISIBLEON(c, m) && !c->isfloating && !c->isfullscreen`. Because `clients` has one node per window, a multi-tag window is naturally laid out and rendered once.
   - `printstatus` (`dwl.c:2511-2546`): computes `occ` and `urg` tag masks across clients on `m`, prints `m->tagset[m->seltags]`, focused client's `tags`, and `m->ltsymbol`.
8. **Monitor removal and output layout changes (`cleanupmon`, `closemon`, `updatemons`)**:
   - `cleanupmon` (`dwl.c:902-938`) tears down scene output, layer surfaces, listeners, lock surface, and calls `closemon(m)`.
   - `updatemons` (`dwl.c:3508-3637`) also calls `closemon(m)` when an output is disabled (and not asleep).
   - `closemon` (`dwl.c:981-1005`): if `m == selmon`, selects the first remaining enabled output (or `NULL`). Migrates every client with `c->mon == m` via `setmon(c, selmon, c->tags)`, preserving `c->tags` even when `selmon == NULL`. When a monitor later becomes enabled in `updatemons` (`dwl.c:3612-3617`), detached mapped clients (`!c->mon`) are reattached with `setmon(c, selmon, c->tags)`.

---

## 2. State Ownership Taxonomy

Separating ownership prevents policy logic from leaking into wlroots lifecycle code or accidentally coupling outputs:

| Domain | Owns | Does Not Own |
| --- | --- | --- |
| **Tag** (`DwlTagProfile`, scoped to one output + one tag index, plus a separate `all_profile` per output) | Layout pair `layouts[2]`, active layout slot `sel_layout`, master ratio `mfact`, master count `nmaster`, per-tag gaps (`gaps_enabled`, `gap_px`), remembered `last_focus` client ID. (Future M1/M4 extensions: stack weights, scroll viewport.) | Client lifetime, tiling order, output geometry, view mask. |
| **View** (`DwlViewState`, held as `cur` and `prev` on an output) | Normalized nonzero tag bitmask `mask`, `primary_tag` (0-based index), explicit `is_all_tags` flag. | Per-tag preferences (references them via `is_all_tags` / `primary_tag`), client tag masks. |
| **Client** (`Client` / `DwlTagClient`) | Stable session ID (`DwlClientId`), assigned `output_id` (or `0` when detached), nonzero normalized `tags` bitmask, transient `parent_id`, `is_floating`, `is_fullscreen`, `isurgent`, membership in global `clients` (tiling order) and `fstack` (MRU focus order), geometry/scene/wlroots surface lifetime. | Active view masks, per-tag layout settings. |
| **Output** (`Monitor` / `DwlOutputTags`) | Stable session ID (`DwlOutputId`), `tag_count` (`1..31`) and derived `tag_mask`, `cur` and `prev` `DwlViewState`, `all_profile`, `tags[0..tag_count-1]`, monitor/usable boxes (`m`, `w`), layer surfaces, lock surface, enabled/asleep state. | Clients belonging to other outputs, global focus order (`fstack`) or global tiling order (`clients`). |

---

## 3. Executable Tag Contract and Edge-Case Semantics

The standalone model in `prototypes/tags/tag_state.{h,c}` implements `PLAN.md` M1 and `DECISIONS.md` D04 with the following exact rules:

1. **Tag indexing and masks (no negative shifts, no sentinel array index)**:
   - Valid `tag_count` is strictly `1 <= tag_count <= 31` (`DWL_TAG_MAX_COUNT = 31`).
   - `tag_mask = (1u << tag_count) - 1u`. For `tag_count == 31`, `1u << 31` is `0x80000000u` (well-defined unsigned 32-bit shift) and `tag_mask` is `0x7FFFFFFFu`.
   - Tag indices are **0-based** (`0 .. tag_count - 1`). Single-tag masks use `dwl_tag_bit(idx)` which checks `idx < DWL_TAG_MAX_COUNT` before shifting.
   - `all_profile` is an explicit field on `DwlOutputTags`, never slot `0` of `tags[]`.
   - Every incoming mask is normalized with `norm = raw_mask & tag_mask` **before** any comparison or mutation.

2. **One tag (`tag_count == 1`)**:
   - `tag_mask == 0x1u`. On a 1-tag output, viewing all tags is indistinguishable from viewing tag 0 after normalization.
   - Therefore `is_all_tags` is defined as `(tag_count > 1 && norm_mask == tag_mask)`.
   - For `tag_count == 1`, `is_all_tags` is always `false`, `cur.mask == 1u`, `cur.primary_tag == 0`, and `tags[0]` is always the active profile (never stranded). `view(1u)` and `view(~0u)` return `DWL_TAG_NO_CHANGE`; `toggleview(1u)` returns `DWL_TAG_ERR_EMPTY_MASK`.

3. **Empty masks and out-of-range bits**:
   - Any operation whose normalized mask is `0` (`raw_mask == 0` or only bits `>= tag_count` set, e.g., `1u << 9` on 9 tags or `1u << 31` on 31 tags) returns `DWL_TAG_ERR_EMPTY_MASK` with no state mutation.
   - `toggleview` and `toggletag` also reject any mask where `current ^ norm == 0` with `DWL_TAG_ERR_EMPTY_MASK`.
   - `dwl_output_tags_view` and `dwl_output_tags_view_previous` are distinct operations. The legacy adapter `dwl_output_tags_view_arg(ot, raw_arg_ui)` routes `raw_arg_ui == 0` to `view_previous` and nonzero `raw_arg_ui` to `view` — fixing stock `dwl.c`'s bug where nonzero out-of-range bits triggered Alt+Tab.

4. **Combined views and primary tag selection**:
   - When transitioning to a non-all-tags mask `norm` (via `view` or `toggleview`):
     - If the previous view was NOT in all-tags (`!old.is_all_tags`) and `old.primary_tag` is still set in `norm`, retain `primary_tag = old.primary_tag`.
     - Otherwise, select the **lowest set bit** in `norm` (`dwl_tag_lowest_bit`).
   - Layout mutations (`set_layout`, `toggle_layout`, `set_mfact`, `adjust_mfact`, `inc_nmaster`, `set_gaps`, `toggle_gaps`, `adjust_gaps`) affect **only the active profile** (`all_profile` when `is_all_tags`, else `tags[cur.primary_tag]`). Other tags in a combined view are untouched.
   - `toggleview` mutates `cur` in place without overwriting `prev`, preserving stock dwl's Alt+Tab ergonomics.

5. **All-tags entry and exit (`tag_count > 1`)**:
   - Entering: whenever `norm == tag_mask` via `view(~0u)`, `view(tag_mask)`, or `toggleview` turning on the last remaining bit, `cur.is_all_tags` becomes `true` and the active profile switches to `all_profile`. (`view` saves the prior `DwlViewState` in `prev`; `toggleview` keeps `prev` intact.)
   - Exiting via `view_previous` (Alt+Tab): swaps `cur` and `prev` atomically, restoring the exact previous `mask`, `primary_tag`, and `is_all_tags` (allowing repeated Alt+Tab oscillation in and out of all-tags, or between two combined views even if their masks match while `primary_tag` differs).
   - Exiting via `view(partial)` or `toggleview(bit)`: since `old.is_all_tags` was `true` (no single primary tag was active), `cur.is_all_tags` becomes `false` and `cur.primary_tag` is the lowest selected bit of the resulting mask.

6. **Disappearing focused clients, fullscreen precedence, and multi-tag single render**:
   - Focus resolution for an output (`dwl_world_resolve_focus`) is deterministic:
     1. Compute `top_fs`: topmost visible fullscreen client on that output in `focus_order` (or `NONE`).
     2. Check active profile's `last_focus`: if it refers to a live client on this output that is visible under `cur.mask` and eligible (`!top_fs || id == top_fs || parent_id == top_fs`), choose it.
     3. Otherwise scan `focus_order` for the first live, visible, eligible client on this output (or `NONE`).
     4. Store the resolved ID back into `active_profile->last_focus` (clearing stale IDs). If this output is `selected_output`, update `focused_client` and promote it to the head of `focus_order` without modifying `tiling_order`.
   - On client unmap/destroy (`dwl_world_unmap_client`), the client ID is purged from every output's `tags[]` and `all_profile` (`dwl_output_tags_forget_client`) and focus is re-resolved immediately.
   - On client retag or cross-output move while hidden, any lingering `last_focus` on the hidden tag fails the live+output+visibility check when that tag is later viewed, falling back cleanly to the top live MRU client on that tag.
   - A newly mapped client that is visible and eligible on its output updates the active profile's `last_focus` so newly launched visible windows gain focus, while clients mapped onto hidden tags via rules do not steal focus.
   - Multi-tag clients appear once in `tiling_order`, so `dwl_world_collect_visible` emits each visible client **exactly once** regardless of how many of its tags are selected.

7. **Monitor removal and reattach (`closemon` / `updatemons`)**:
   - Removing an output migrates its clients to the fallback output (or `selected_output` if another remains), preserving `c->tags` normalized against the fallback output's `tag_mask`. If normalization yields `0` (only possible with heterogeneous per-output `tag_count`), `c->tags` safely falls back to `fallback->cur.mask`. The fallback output's views and per-tag profiles are never overwritten.
   - Removing the last output detaches clients (`output_id = 0`) while preserving their `tags` and clears `selected_output` and `focused_client`.
   - Adding a new output when `selected_output == 0` reattaches detached clients (normalizing `c->tags` or falling back to `cur.mask`) and resolves focus.

8. **Validated setting bounds (UB-free)**:
   - `mfact`: rejects `NaN` and values outside `[0.1f, 0.9f]`.
   - `nmaster` and `gap_px`: computed in `int64_t` and clamped to `[0, INT_MAX]`, avoiding signed overflow UB even for `INT_MIN` / `INT_MAX` deltas.
   - `layout_id`: must be `< layout_count`; `sel_layout` must be `0` or `1`.

---

## 4. Community Patch Reuse Analysis (`pertag`)

Evaluated against `https://codeberg.org/dwl/dwl-patches/src/branch/main/patches/pertag` (referenced in `PLAN.md`).

**Recommendation**: **Do not adapt `pertag.patch` verbatim.** Use the clean-room standalone module from `prototypes/tags/` (licensed under this repository's existing license; no code copied from `dwl-patches`).

Reasons:
1. **Raw vs. masked all-tags comparisons**: The classic dwm/dwl `pertag` patch checks `arg->ui == ~0` in `view()` and `newtagset == ~0` in `toggleview()`. Because `newtagset` is masked with `TAGMASK` and `TAGCOUNT <= 31`, `newtagset == ~0` is always false (bit 31 is 0), so completing all tags via `toggleview` never enters the all-tags profile, and calling `view(TAGMASK)` behaves differently from `view(~0u)`.
2. **Undefined behavior on sentinel shift**: `pertag` stores the all-tags profile at array index `0` and uses `curtag == 0` as a sentinel, then tests `!(newtagset & 1 << (curtag - 1))`. When `curtag == 0`, `curtag - 1` underflows (or is negative if signed), invoking C undefined behavior on the left shift.
3. **Missing fork requirements**: `pertag` lacks per-tag `gaps`, per-tag `last_focus` (with stale-ID defense), full `prev` view fidelity (restoring both mask and non-lowest `primary_tag` on Alt+Tab), explicit `tag_count == 1` normalization, error status codes for IPC/action validation, and wlroots independence for unit testing.

---

## 5. Integration Sketch for Wave 1 (`A1` / `L1`)

### 5.1 Proposed Module and Ownership

- **Headers / Source**: Promote the per-output layer (`DwlOutputTags`, `DwlTagProfile`, `DwlViewState`, `DwlTagDefaults`, `DwlTagStatus`, and `dwl_tag_*` / `dwl_output_tags_*`) to `include/tags.h` (Lead-owned contract) and `src/tags.c` (A-owned implementation), with unit tests in `tests/layouts/test_tags.c`.
- **Lifetime**: Embed `DwlOutputTags tags;` directly by value inside `struct Monitor` (no separate heap allocation, zero extra failure paths in `createmon` or leak paths in `cleanupmon`).
- **Session IDs**: `DwlOutputTags` stores `DwlClientId` (`uint64_t`, `0 = none`) and `DwlOutputId` (`uint64_t`, `0 = none`), never raw `Client *` or `Monitor *` pointers (satisfies `AGENTS.md` and `D06`). Before full `L1` ID registries land, the lead can add monotonic non-reused `uint64_t id` fields to `Client` and `Monitor` (assigned on creation, looked up via a small helper) so `A1` needs no pointer-in-state workarounds.

### 5.2 Migration Points in `dwl.c` and `config.def.h`

| Current `dwl.c` Location | Proposed Change in `A1` |
| --- | --- |
| `Monitor` (`dwl.c:221-227`) | Replace `lt[2]`, `seltags`, `sellt`, `tagset[2]`, `mfact`, `nmaster` with `DwlOutputTags tags;`. Keep `ltsymbol[16]` as a display cache (or derive from active layout). |
| `VISIBLEON(C, M)` (`dwl.c:83`) | `((M) && (C)->mon == (M) && ((C)->tags & (M)->tags.cur.mask))`. |
| `createmon` (`dwl.c:1281-1290`) | Populate `DwlTagDefaults` from matching `MonitorRule` (mapping `r->lt` pointer to layout index `0..LENGTH(layouts)-1`) and call `dwl_output_tags_init(&m->tags, m->id, &defaults)`. |
| `view` (`dwl.c:3669-3679`) | Call `dwl_output_tags_view_arg(&selmon->tags, arg ? arg->ui : 0)` (or typed `view`/`view_previous` once `L1` actions exist). Only refocus/arrange/printstatus on `DWL_TAG_OK`. |
| `toggleview` (`dwl.c:3337-3347`) | Call `dwl_output_tags_toggleview(&selmon->tags, arg ? arg->ui : 0)`. Only refocus/arrange/printstatus on `DWL_TAG_OK`. |
| `tag`, `toggletag` (`dwl.c:3252`, `3323`) | Normalize via `dwl_tag_normalize_mask(arg->ui, selmon->tags.tag_count)`. Guard empty mask, update `sel->tags`, refocus, arrange, printstatus. |
| `setlayout` (`dwl.c:2846-2857`) | Map `arg->v` (`const Layout *`) to layout index (or call `dwl_output_tags_toggle_layout` when `!arg || !arg->v`); sync `ltsymbol`, arrange, printstatus on `DWL_TAG_OK`. |
| `setmfact` (`dwl.c:2861-2872`) | Check `layouts[active_lt].arrange != NULL`; call `dwl_output_tags_adjust_mfact` (when `arg->f < 1.0f`) or `dwl_output_tags_set_mfact(..., arg->f - 1.0f)`. Arrange on `DWL_TAG_OK`. |
| `incnmaster` (`dwl.c:1881-1887`) | Call `dwl_output_tags_inc_nmaster(&selmon->tags, arg->i)`. Arrange on `DWL_TAG_OK`. |
| `focustop` (`dwl.c:1818-1834`) | Check `dwl_output_tags_active_profile(&m->tags)->last_focus` first (validating live client on `m`, `VISIBLEON`, and fullscreen/parent eligibility) before falling back to the existing `fstack` scan. |
| `focusclient` (`dwl.c:1696-1772`) | After updating `fstack` and `selmon` (when `!locked` and managed `c`), call `dwl_output_tags_record_focus(&c->mon->tags, c->id)`. |
| `mapnotify` / `setmon` (`dwl.c:2148`, `2891`) | Use `m->tags.cur.mask` when `newtags == 0`. On moving away from `oldmon`, call `dwl_output_tags_forget_client(&oldmon->tags, c->id)`. On mapping a visible eligible client, record it as `last_focus` on its output's active profile. |
| `unmapnotify` (`dwl.c:3461-3506`) | Call `dwl_output_tags_forget_client(&m->tags, c->id)` across active monitors before `setmon(c, NULL, 0)` and focus resolution. |
| `closemon` / `updatemons` (`dwl.c:981`, `3612`) | Preserve `c->tags` on migration/detach; normalize against destination `tag_mask` with fallback to `dst->tags.cur.mask` if disjoint. |
| `arrange`, `tile`, `monocle`, `printstatus` | Read active `DwlTagProfile` for `lt`, `mfact`, `nmaster` (and `gaps` once `A1` gaps land), and `m->tags.cur.mask` for status output. Status wire format remains 100% backward-compatible. |

### 5.3 Failure Behavior and Shared-Interface Request for Lead

- Pure tag functions never allocate, never abort, and never invoke callbacks; invalid inputs return `DwlTagStatus` error codes and leave state untouched.
- **Proposed shared additions for `L1`/`A1`**:
  1. Monotonic `uint64_t id` on `Client` and `Monitor` (owned by `client.c` / `monitor.c`, never `0`, never reused within a session).
  2. Layout index helper `int layout_index_of(const Layout *lt)` (or layout table passed in `DwlTagDefaults`) so `src/tags.c` stays decoupled from `config.h`'s `layouts[]` array.

### 5.4 Open Questions for Lead Disposition

1. **Exiting all-tags via `toggleview(bit)`**: The prototype selects the lowest remaining set bit (stateless and deterministic from `cur.mask`). Alternative: store a hidden `pre_all_primary` inside `DwlViewState` to restore if still set. Recommend keeping stateless lowest-bit selection (matches `PLAN.md` M1 wording and avoids path-dependent hidden state).
2. **`setmfact` in floating layout**: Stock `dwl.c:2865` ignores `setmfact` when `lt->arrange == NULL`. Should IPC/actions allow editing `mfact` on a tag while floating (effective when switching back to tiled), or keep the guard? Recommend keeping `dwl_output_tags_*` layout-agnostic and letting interactive `setmfact` apply the guard if desired.
3. **Global `TAGCOUNT` vs. per-output `tag_count`**: The model already supports per-output `tag_count` (`1..31`) cleanly, including safe fallback during cross-output migration. Confirm whether `A1` fixes all outputs to global `TAGCOUNT` initially (simpler `config.def.h`) while keeping `tag_count` in `DwlOutputTags` for future output rules.
4. **Gap fields in `DwlTagProfile`**: `gaps_enabled` + single `gap_px` are included now as placeholders. `A1` gaps design can expand this to inner/outer gaps and smart-gap flags without changing view/focus semantics.

---

## 6. One-Command Standalone Test and Expected Results

From repository root:

```bash
make -C prototypes/tags test
```

Additional sanitizer and compiler checks:

```bash
make -C prototypes/tags asan
make -C prototypes/tags clean && make -C prototypes/tags CC=clang test
make -C prototypes/tags clean
```

### Compiler, Flags, and Exact Expected Output

- **Compiler**: `cc` (GCC 16.2.1; also verified with `clang`)
- **Flags**: `-std=c11 -g -O1 -Wpedantic -Wall -Wextra -Werror -Wdeclaration-after-statement -Wshadow -Wunused-macros -Werror=strict-prototypes -Werror=implicit -Werror=return-type -Werror=incompatible-pointer-types -Wfloat-conversion -Wconversion -Wsign-conversion -fsanitize=undefined -fno-sanitize-recover=all`
- **Exact expected stdout** (exit code `0`):

```text
tag_state tests: 7 groups, 822 checks, 0 failures
```

### Covered Test Groups

1. `test_mask_helpers`: `dwl_tag_mask_all`, `dwl_tag_bit`, `dwl_tag_lowest_bit` across `0`, `1`, `9`, `31`, `32`, `UINT32_MAX`, out-of-range bit 31.
2. `test_init_validation`: valid 1-tag init plus invalid arguments (`NULL`, `output_id == 0`, `tag_count` `0`/`32`, `layout_count == 0`, out-of-range layout index, `sel_layout == 2`, `mfact` `NaN`/`0.05`/`0.95`, negative `nmaster`/`gap_px`).
3. `test_view_tables`: table-driven state transitions for **1, 9, and 31 tags** — single/combined views, primary retention vs. lowest-bit fallback, repeated Alt+Tab (`view_previous` and legacy `view_arg(0)`), out-of-range rejection (`view_arg(1<<9)` and `view_arg(1<<31)` never triggering Alt+Tab), all-tags entry (`~0u`, `TAGMASK`, `toggleview`) and exit (`view`, `toggleview`, `view_previous`), empty-mask rejection.
4. `test_per_tag_settings`: independent `set_layout`, `toggle_layout`, `set_mfact`, `adjust_mfact`, `inc_nmaster`, `set_gaps`, `toggle_gaps`, `adjust_gaps` across tag 0, tag 30 (tag #31), combined views, and `all_profile`, plus `NaN`, out-of-range, and `INT_MIN`/`INT_MAX` saturation without UB.
5. `test_two_outputs_and_lifecycle`: two independent outputs (9-tag and 31-tag), hidden-tag client unmap recovery (`PLAN.md` M1 exit test), visible last-client unmap, multi-tag per-tag focus memory and single-render verification, `tag`/`toggletag` error checks, fullscreen + transient child precedence, cross-output client move, heterogeneous monitor removal fallback, last-output removal (detach preserving tags), and reattach onto a 1-tag output.
6. `test_seeded_invariants`: 500 deterministic seeded pseudo-random operations across 2 outputs verifying full world invariants after every single step.
7. `test_edge_and_error_cases`: NULL-pointer error paths, duplicate/missing IDs, same-mask/different-primary Alt+Tab swap, 31-tag `toggleview` all-tags completion, combined-view cross-tag `last_focus` fallback, hidden-tag client move/retag focus recovery, `tiling_order` invariance across focus/view operations, and homogeneous `closemon` tag preservation.
