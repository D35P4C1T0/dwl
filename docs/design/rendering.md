# Rendering Architecture, SceneFX Compatibility, and Animation Timing (Task B0)

- **Base revision:** `c1d3ddec6d6559650d7435c126be97bed1a9a86a` (local `develop`)
- **Pinned wlroots:** `0.21.0-dev` at [`9c05a3a16c4d7fcd96845a0d396320e13e1f2c77`](https://gitlab.freedesktop.org/wlroots/wlroots/-/commit/9c05a3a16c4d7fcd96845a0d396320e13e1f2c77) (private prefix `$HOME/.local/opt/wlroots-0.21`, Decision `D02`)
- **Inspected SceneFX:** `main` at [`40c7188fe44e0701987ae690f7bbef7376efa8d4`](https://github.com/wlrfx/scenefx/commit/40c7188fe44e0701987ae690f7bbef7376efa8d4) (version `0.5.0`; latest tag `0.5` at [`37ccd723bef49e6891156ffafce8f549f01446cc`](https://github.com/wlrfx/scenefx/tree/0.5))
- **Scope:** Design audit and isolated timing prototype (`prototypes/render/`). No live compositor or renderer code is modified here (`D05`).

---

## 1. Current Rendering, Transaction, Capture, and Destruction Trace

All line references below are to [dwl.c](../../dwl.c) and [client.h](../../client.h) at base `c1d3ddec`.

### 1.1 Scene Graph Ownership and Layering

`setup()` (`dwl.c:2972-2977`, `3057-3063`) builds one global `struct wlr_scene *scene`:

1. `root_bg` (`wlr_scene_rect`) — direct child of `&scene->tree`, sized to `sgeom` in `updatemons()`.
2. `layers[NUM_LAYERS]` (`wlr_scene_tree`), ordered bottom-to-top (`dwl.c:90-91`):
   `LyrBg`, `LyrBottom`, `LyrTile`, `LyrFloat`, `LyrTop`, `LyrFS`, `LyrUnmanaged`, `LyrOverlay`, `LyrIMPopup`, `LyrBlock`.
3. `drag_icon` (`wlr_scene_tree`), placed explicitly below `layers[LyrBlock]`.
4. `locked_bg` (`wlr_scene_rect`) and `lock->scene` (`wlr_scene_tree`) live inside `layers[LyrBlock]` (`dwl.c:3061-3063`, `2126`).
5. Per-monitor `m->fullscreen_bg` (`wlr_scene_rect`) lives in `layers[LyrFS]` (`dwl.c:1328-1329`) and `m->scene_output` (`wlr_scene_output`) attaches the output viewport (`dwl.c:1337`).
6. Per-client scene nodes created in `mapnotify()` (`dwl.c:2144-2189`):
   - `c->scene` (`wlr_scene_tree`, starts disabled in `LyrTile`, later reparented in `applygeom()`).
   - `c->scene_surface` (`wlr_scene_xdg_surface_create` or `wlr_scene_subsurface_tree_create`), child of `c->scene`.
   - `c->border[0..3]` (`wlr_scene_rect`, top/bottom/left/right), children of `c->scene`.
   - `c->snapshot` (`wlr_scene_node *`), created lazily during `resize()` as a child of `c->scene` placed above `c->scene_surface`.
   - Separate per-client `c->image_capture_scene` (`wlr_scene`, `restack_xwayland_surfaces = 0`) containing `c->image_capture_tree` for foreign toplevel capture (`dwl.c:2184-2188`).

### 1.2 Snapshots and Retained Buffers

`snapshot(node, parent, data)` (`dwl.c:3183-3228`) recursively clones enabled `TREE`, `RECT`, and `BUFFER` nodes:

- `WLR_SCENE_NODE_RECT`: creates a new `wlr_scene_rect` copying `width`, `height`, and `rect->color`.
- `WLR_SCENE_NODE_BUFFER`: creates a new `wlr_scene_buffer`, copies `dst_width`, `dst_height`, `opaque_region`, `opacity`, `filter_mode`, `transfer_function`, `primaries`, `color_encoding`, `color_range`, `src_box`, `transform`, and calls `wlr_scene_buffer_set_buffer(buffer, src->buffer)`.
  - Inside wlroots, `wlr_scene_buffer_set_buffer()` calls `wlr_buffer_lock(src->buffer)`. The underlying client buffer (SHM or DMA-BUF) stays locked until the snapshot `wlr_scene_buffer` is destroyed or cleared.
- Two call sites exist today:
  1. **Resize snapshot** (`resize()`, `dwl.c:2620-2625`): clones `&c->scene_surface->node` into `c->scene` with `data = c`, then disables `c->scene_surface`. `xytonode()` (`dwl.c:3605-3608`) falls back to `c = node->data` for buffer nodes without a `wlr_scene_surface` so pointer targeting still identifies the client during a resize transaction.
  2. **Unmap ghost** (`unmapnotify()`, `dwl.c:3401-3409`): clones `&c->scene->node` (surface + borders) into `c->scene->node.parent` with `data = NULL` and pushes it into the global `ghosts` `wl_array`, preventing a visual hole until surviving clients resize.

### 1.3 Transaction Lifecycle, Configure Acks, and Timeout

```text
arrange(m) / setmon() / unmapnotify()
  └─ layout -> resize(c, geo, interact=0)
       ├─ client_set_bounds(c, geo.w, geo.h)
       ├─ applybounds(c, bbox) -> updates logical target c->geom
       ├─ serial = client_set_size(c, w - 2*bw, h - 2*bw)
       │    ├─ XDG: returns configure serial if scheduled size changed, else 0
       │    └─ X11: sends configure; returns 1 if target != current surface size
       ├─ fast path (interact || (!resize_serial && geom == current)):
       │    └─ applygeom(c) immediately (no wait, no snapshot)
       └─ deferred path (resize_serial != 0 or geom != current):
            ├─ if resize_serial: snapshot(scene_surface), hide live surface,
            │                    client_send_frame_done(c)
            └─ transactionschedule() -> arms one-shot transaction_idle
                 └─ transactioncheck() (on event-loop idle):
                      ├─ if any visible client on enabled output has resize_serial != 0:
                      │    arm transaction_timer (100 ms, only if !transaction_waiting)
                      └─ else: transactionapply()
```

- **Configure acknowledgment:**
  - XDG (`commitnotify()`, `dwl.c:1092-1102`): marks ready when `c->resize_serial && c->surface.xdg->current.configure_serial >= c->resize_serial`, then calls `transactioncommit(c, ready)`. If `c->late_serial` is satisfied on a subsequent commit after a timeout, schedules `refocuspointer` on idle.
  - X11 (`commitx11()`, `dwl.c:3666-3673`): marks ready when `surface->current.width == c->geom.width - 2*c->bw && surface->current.height == c->geom.height - 2*c->bw`.
  - `transactioncommit(c, ready)` (`dwl.c:3352-3360`): if ready, clears `c->resize_serial` and schedules `transactioncheck()`; if not ready while `c->snapshot` is active, calls `client_send_frame_done(c)` because `wlr_scene` suppresses `frame_done` for disabled surface nodes.
- **Timeout:** `transactiontimeout()` (`dwl.c:3367-3371`) fires after `TRANSACTION_TIMEOUT` (100 ms) and invokes `transactionapply()` unconditionally. `transaction_waiting` ensures successive layout changes during a pending wait do not extend the deadline unboundedly.
- **Commit to scene (`transactionapply()`, `dwl.c:3297-3328`):**
  1. Disarms `transaction_timer`, resets `transaction_waiting = 0`.
  2. Destroys every node in `ghosts` and sets `ghosts.size = 0`.
  3. For each client in `clients`: records any unacked `resize_serial` into `late_serial`, clears `resize_serial`, toggles `c->scene` enabled state via `VISIBLEON(c, c->mon)`, and calls `applygeom(c)`.
  4. `applygeom(c)` (`dwl.c:562-594`): reparents `c->scene` to `LyrFS`/`LyrFloat`/`LyrTile`, copies `c->current = c->geom`, destroys `c->snapshot` and re-enables `c->scene_surface`, moves `c->scene`, resizes/repositions `c->border[0..3]`, and updates `wlr_scene_subsurface_tree_set_clip()` on both `c->scene_surface` and `c->image_capture_tree`.
  5. Updates `m->fullscreen_bg`, refreshes pointer focus (`motionnotify(0, ...)`), and re-evaluates idle inhibitors (`checkidleinhibitor(NULL)`).

### 1.4 Output Frames, Damage, and Presentation

- `createmon()` (`dwl.c:1302`) connects `wlr_output->events.frame` to `rendermon()`.
- `rendermon()` (`dwl.c:2546-2561`):
  ```c
  if (!wlr_scene_output_needs_frame(m->scene_output))
      return;
  wlr_scene_output_commit(m->scene_output, NULL);
  clock_gettime(CLOCK_MONOTONIC, &now);
  wlr_scene_output_send_frame_done(m->scene_output, &now);
  ```
- **Damage tracking** is handled internally by `wlr_scene` via `m->scene_output->damage_ring` and `pending_commit_damage`: mutating a scene node's position, size, opacity, buffer, or enabled flag damages only the affected bounding regions and triggers `wlr_output_schedule_frame()` automatically. When nothing changes, `wlr_scene_output_needs_frame()` is false and no frame is committed (**zero idle redraws**).
- **Presentation time:** `setup()` creates `wlr_presentation_create(dpy, backend, 2)` (`dwl.c:3029`), which `wlr_scene` uses internally for client `wp_presentation_time` feedback. `dwl` does not yet attach a listener to `wlr_output->events.present` or pass a `struct wlr_scene_timer` via `wlr_scene_output_state_options`.

### 1.5 Capture Paths

`dwl.c` currently enables four capture protocols:

| Protocol / wlroots global | Setup site | Data source | Notes |
| --- | --- | --- | --- |
| `wlr_export_dmabuf_manager_v1` | `dwl.c:3020` | Raw committed `wlr_output` buffer | Captures entire output including transitions/overlays |
| `wlr_screencopy_manager_v1` (deprecated in wlroots 0.21) | `dwl.c:3021` | Raw committed `wlr_output` buffer | Marked deprecated in `wlr_screencopy_v1.h:18` |
| `wlr_ext_image_copy_capture_manager_v1` + `wlr_ext_output_image_capture_source_manager_v1` | `dwl.c:3022-3023` | Raw committed `wlr_output` buffer | Disables direct scanout while active (`wlr_ext_image_capture_source_v1.h:162`) |
| `wlr_ext_foreign_toplevel_image_capture_source_manager_v1` | `dwl.c:3068-3071`, `capturerequest()` (`dwl.c:814-832`) | Per-client `c->image_capture_scene` / `c->image_capture_tree` | Isolated from main `scene`; `arrange()` keeps captured off-tag clients unsuspended (`dwl.c:628-631`) |

### 1.6 Destruction and Renderer Recovery

- **Client unmap (`unmapnotify()`, `dwl.c:3390-3431`):** clears `grabc` and `focused_client`, creates ghost snapshot, removes from `clients`/`fstack`, calls `setmon(c, NULL, 0)`, destroys `foreign_toplevel_handle`, destroys `c->image_capture_scene->tree.node` (and clears `image_capture_scene`/`source`/`tree`), destroys `c->scene->node` (which automatically destroys child `c->snapshot` and `c->border[0..3]`), and clears `c->snapshot`, `resize_serial`, `late_serial`, `current`.
- **Client destroy (`destroynotify()`, `dwl.c:1604-1634`):** unlinks all listeners and frees `Client`.
- **Monitor destroy (`cleanupmon()`, `dwl.c:907-940`):** destroys `m->scene_output` first, destroys layer surfaces, unlinks `destroy`/`frame`/`request_state` listeners, cleans up `m->lock_surface`, migrates clients via `closemon(m)`, destroys `m->fullscreen_bg`, and frees `Monitor`.
- **Compositor shutdown (`cleanup()`, `dwl.c:859-904`):** removes `transaction_idle` and `transaction_timer`, releases `ghosts` array storage, destroys `dpy`, then destroys `&scene->tree.node` (freeing any remaining ghost nodes).
- **GPU reset (`gpureset()` / `recreaterenderer()`, `dwl.c:1866-1872`, `2505-2537`):** defers renderer/allocator recreation to event-loop idle, re-initializes outputs, and schedules a frame. Note: any future compositor-owned GPU resources (textures, FBOs, or custom `wlr_ext_image_capture_source_v1` holding `alloc`/`drw`) must subscribe to teardown or be rebuilt on renderer loss.

### 1.7 Where Animation Runs Without Resizing Clients Every Frame

A client must **never** receive per-frame `xdg_toplevel.configure` or `xwayland_surface_configure` calls during an animation:

1. **Logical state & configure happen once** in `arrange()` -> `resize()` -> `transactionapply()`. `c->geom` is always the authoritative committed target rectangle; clients commit a single buffer at their final size.
2. **Visual interpolation starts at `transactionapply()`** (comparing previous visual state against newly committed `c->geom` / opacity / visibility), NOT inside `tile()` or `resize()`.
3. **Per-frame advancement runs in `rendermon()`** (or a single pre-commit render step triggered per output `frame` event) using a monotonic timestamp (`CLOCK_MONOTONIC` or predicted next presentation time from `wlr_output_event_present.when + refresh`):
   - **Move / scroll / swap:** update `wlr_scene_node_set_position(&c->scene->node, anim_x, anim_y)` and `c->border[0..3]` geometry only.
   - **Resize transitions without re-configuring clients:** keep the single target-sized buffer from `c->scene_surface` and either (a) crossfade/scale a short-lived pre-transition `snapshot()` into the target size using `wlr_scene_buffer_set_dest_size()` + `wlr_scene_buffer_set_opacity()`, or (b) animate a clip box (`wlr_scene_subsurface_tree_set_clip()`) for scroll/reveal motions.
   - **Dimming / fade:** animate alpha on a per-client dim `wlr_scene_rect` or `wlr_scene_buffer_set_opacity()`.
4. **Frame pacing and idle stop:** after `wlr_scene_output_commit()`, call `wlr_output_schedule_frame(m->wlr_output)` **only if** at least one animation targeting `m` still has `anim_is_active() == 1`. Once all animations finish or cancel, no frame is scheduled and idle CPU wakeups drop to zero.

---

## 2. Pinned wlroots 0.21 Headers and SceneFX Compatibility Audit

### 2.1 Pinned wlroots 0.21 Capabilities Verified in Local Headers

Inspected directly in `$HOME/.local/opt/wlroots-0.21/include/wlroots-0.21/`:

- **Scene graph (`wlr/types/wlr_scene.h`):** supports `wlr_scene_rect` (premultiplied RGBA), `wlr_scene_buffer_set_opacity()`, `wlr_scene_buffer_set_dest_size()`, `wlr_scene_buffer_set_source_box()`, `wlr_scene_subsurface_tree_set_clip()`, `wlr_scene_output_needs_frame()`, `wlr_scene_output_commit()` with `struct wlr_scene_output_state_options { struct wlr_scene_timer *timer; struct wlr_color_transform *color_transform; struct wlr_swapchain *swapchain; }`, and `wlr_scene_timer_get_duration_ns()`.
- **Output presentation & timing (`wlr/types/wlr_output.h`):** exposes `wlr_output->events.present` carrying `struct wlr_output_event_present { commit_seq, presented, when, seq, refresh, flags }` with `WLR_OUTPUT_PRESENT_VSYNC`, `HW_CLOCK`, `HW_COMPLETION`, and `ZERO_COPY`.
- **Render pass (`wlr/render/pass.h`, `wlr/render/wlr_renderer.h`):** supports `wlr_render_timer_create()` / `wlr_render_timer_get_duration_ns()`, `wlr_renderer.features.{input_color_transform, output_color_transform, timeline}`, and `wlr_render_pass_add_texture()` / `add_rect()`.
- **Promoted color transform API (`wlr/render/color.h`):** wlroots 0.21 promoted `enum wlr_color_transform_type`, `struct wlr_color_transform`, `struct wlr_color_transform_{inverse_eotf,lut_3x1d,matrix,pipeline}`, and `wlr_color_transform_*()` functions into the public header `<wlr/render/color.h>`.
- **Scene tree private layout (`wlr/types/wlr_scene.h:90-99`):** `struct wlr_scene_tree` now contains `WLR_PRIVATE { struct wlr_box bounding_box; bool bounding_box_valid; }`.

### 2.2 Named SceneFX Revision Audit

- **Repository:** `https://github.com/wlrfx/scenefx`
- **Inspected commit:** `40c7188fe44e0701987ae690f7bbef7376efa8d4` (`main`, 2026-12-01, project version `0.5.0`)
- **Latest release tag:** `0.5` (`37ccd723bef49e6891156ffafce8f549f01446cc`)
- **Upstream branches checked via `git ls-remote`:** no `wlroots-0.21` or `0.6` branch/tag exists upstream.
- **Comparison reference (`PLAN.md`):** MangoWM (`fbb780e37d365128c1dc9685b267fe69826391cd`) targets wlroots `0.20` + SceneFX `0.5`.

#### Dependency Constraints (verified from `scenefx/meson.build` and `meson_options.txt`)

- Build system: Meson (`-std=c23`), `wlroots-0.20` (`['>=0.20.0', '<0.21.0']`), `wayland-server >= 1.24.0`, `libdrm >= 2.4.129`, `xkbcommon >= 1.8.0`, `pixman-1 >= 0.43.0`, `egl`, `gbm`, `glesv2`, optional `lcms2`.
- **Renderer backend restriction:** `meson_options.txt:2` defines `option('renderers', type: 'array', choices: ['auto', 'gles2'])`. SceneFX's `fx_renderer` is **GLES2-only** — it has **no Pixman renderer** and **no Vulkan renderer**. Therefore, headless Pixman smoke tests (`WLR_BACKENDS=headless WLR_RENDERER=pixman`, `TESTING.md`) cannot run on `fx_renderer`.

#### Isolated Build Evidence (temp directory only; installed libraries untouched)

1. **Stock `meson setup` with `PKG_CONFIG_PATH="$HOME/.local/opt/wlroots-0.21/lib/pkgconfig:$PKG_CONFIG_PATH"`:**
   - Resolved system `wlroots-0.20` (`0.20.3`) instead of the private `wlroots-0.21` prefix — linking against the wrong wlroots ABI.
2. **Stock `meson.build` with `wlroots-0.20` changed to `wlroots-0.21` only:**
   - Rejected by Meson: `Dependency wlroots-0.21 for host machine found: NO. Found 0.21.0-dev but need: '<0.21.0' ; matched: '>=0.20.0'`.
3. **Patched `meson.build` (`wlroots-0.21`, `<0.22.0`) + `ninja -k 0`:**
   - Meson configured (`gles2-renderer: YES`, `color-management: YES`, `egl: YES`).
   - **23 of 26** C translation units compiled cleanly (including `render/fx_renderer/*.c`, `types/fx/*.c`, `types/output/output.c`).
   - **3 translation units failed with 60 errors:**
     - `render/color.c`
     - `render/color_lcms2.c`
     - `types/scene/wlr_scene.c`
   - **Root cause of compile errors:** SceneFX bundles wlroots-0.20's formerly private `include/render/color.h` and `render/color*.c`, which redefine `enum wlr_color_transform_type`, `struct wlr_color_transform*`, and `wlr_color_transform_*()` now publicly declared in wlroots 0.21's `<wlr/render/color.h>`.

#### Verified Struct-Layout & Symbol-Interposition ABI Incompatibilities

Even if the `render/color.*` compile errors were removed, diffing `scenefx/include/scenefx/types/wlr_scene.h` against pinned `wlroots-0.21/wlr/types/wlr_scene.h` revealed **fatal ABI mismatches**:

| Struct / API | Pinned wlroots 0.21 (`9c05a3a`) | SceneFX 0.5.0 (`40c7188`) | Impact on `dwl` |
| --- | --- | --- | --- |
| `struct wlr_scene_tree` | Includes `WLR_PRIVATE { struct wlr_box bounding_box; bool bounding_box_valid; }` | Lacks `bounding_box` fields | Embedded at offset 0 of `struct wlr_scene`; shifts every `struct wlr_scene` field (`outputs`, `restack_xwayland_surfaces`, etc.) between `libwlroots-0.21.so` and `libscenefx` (`dwl.c:2185` corrupts memory). |
| `struct wlr_scene_buffer` | `events` has `{ outputs_update, output_sample, frame_done }` | Inserts `output_enter` and `output_leave` inside `events` (mid-struct) | Shifts every subsequent field (`point_accepts_input`, `primary_output`, `opacity`, `src_box`, `dst_width/height`, `transform`, `opaque_region`, `WLR_PRIVATE`). |
| `struct wlr_scene_rect` | Has `float color[4]` | Replaces `color[4]` with `corners`, `struct wlr_scene_rect_fill fill`, `accepts_input`, `clipped_region` | Direct field break in `dwl.c:3201` (`snapshot()` reads `rect->color`). |
| Un-overridden `wlr_scene_*` helpers | Implemented inside `libwlroots-0.21.so` against 0.21 struct layouts | **Not** implemented in SceneFX: `wlr_scene_surface_create`, `wlr_scene_xdg_surface_create`, `wlr_scene_subsurface_tree_create`, `wlr_scene_subsurface_tree_set_clip`, `wlr_scene_layer_surface_v1_create`, `wlr_scene_layer_surface_v1_configure`, `wlr_scene_drag_icon_create`, `wlr_ext_image_capture_source_v1_create_with_scene_node` | Calling `libwlroots-0.21.so` helpers on SceneFX-allocated `wlr_scene*` structs reads/writes mismatched offsets -> undefined behavior / crashes. |

#### Verified Results vs. Unknowns

- **Verified:**
  - SceneFX `40c7188` (`0.5.0`) does not build against pinned wlroots `0.21.0-dev` (`9c05a3a`).
  - The incompatibilities include both compile-time header/symbol collisions (`color.h`) and deep struct-layout ABI mismatches (`wlr_scene_tree`, `wlr_scene`, `wlr_scene_buffer`, `wlr_scene_rect`) across un-overridden `libwlroots-0.21` scene helpers used by `dwl`.
  - SceneFX supports GLES2 only (no Pixman or Vulkan).
- **Unknowns (explicitly unverified):**
  - Whether a future upstream SceneFX release (`0.6` / wlroots-0.21 port) will retain ABI compatibility with `wlr_ext_image_capture_source_v1_create_with_scene_node` and `wlr_scene_tree` bounding boxes.
  - Real-GPU performance, shader compilation behavior across Intel/AMD/NVIDIA drivers, and direct-scanout regressions with SceneFX offscreen blur/shadow buffers (cannot be tested until a wlroots-0.21-compatible SceneFX exists and hardware tests are run).
  - Upstream timeline for SceneFX wlroots-0.21 support.

**Disposition input for Decision `D07`:** Do **not** depend on SceneFX for Wave 1–2 rendering work. Keep plain wlroots 0.21 `wlr_scene` as the primary supported renderer, and revisit SceneFX only as an optional compile-time/runtime GLES2 backend once upstream ships an ABI-matched wlroots-0.21 release.

---

## 3. Standalone Interpolation Prototype (`prototypes/render/`)

Files:
- [prototypes/render/anim.h](../../prototypes/render/anim.h)
- [prototypes/render/anim.c](../../prototypes/render/anim.c)
- [prototypes/render/test_anim.c](../../prototypes/render/test_anim.c)
- [prototypes/render/Makefile](../../prototypes/render/Makefile)
- [prototypes/render/README.md](../../prototypes/render/README.md)

### Design Highlights

- **Pure C99, zero wlroots/GPU dependencies:** compiles with dwl's strict warning set (`-Wpedantic -Wall -Wextra -Wdeclaration-after-statement -Wshadow -Wunused-macros -Werror=strict-prototypes -Werror=implicit -Werror=return-type -Werror=incompatible-pointer-types -Wfloat-conversion`).
- **Caller-supplied monotonic time (`uint64_t now_ns`):** never reads system clocks internally; computes `elapsed_ns = now_ns - start_ns` to avoid `uint64_t` addition overflow near `UINT64_MAX`, and rejects backward timestamps (`ANIM_ERR_TIME_BACKWARD`).
- **Validated state:** rejects NULL pointers, negative `width`/`height`, non-finite or out-of-range opacity (`[0.0, 1.0]`), unknown curve enums, and durations above `ANIM_MAX_DURATION_NS` (10 s). Rejected retarget/cancel calls leave active animations untouched.
- **Curves and continuity:** supports `LINEAR`, `EASE_OUT_CUBIC`, `EASE_IN_OUT_CUBIC`, and `HERMITE`. `anim_retarget()` samples the active track at `now_ns` first, guaranteeing exact $C^0$ position continuity on interruption for every curve and $C^1$ velocity continuity for `ANIM_CURVE_HERMITE` (with output clamping so overshoot never yields negative dimensions or opacity outside `[0, 1]`).
- **Zero-duration and no-op settlement:** `duration_ns == 0` or already-at-target transitions finish immediately (`anim_is_active() == 0`) so zero animation frames are scheduled (supports reduced-motion and zero-idle-wakeup invariants).
- **Three cancellation modes:** `ANIM_CANCEL_SNAP_TARGET` (session lock / output disable), `ANIM_CANCEL_STOP_AT_CURRENT` (freeze), and `ANIM_CANCEL_SNAP_START` (overview cancel).

### Deterministic Tests vs. Actual Frame Performance

- **One-command test:** `make -C prototypes/render test` and `make -C prototypes/render test-sanitizers` (ASan + UBSan).
- **Distinction:** These 365 deterministic checks prove **interpolation math, continuity, skip-frame convergence, cancellation, and input validation**. They do **not** measure GPU render duration, kernel page-flip pacing, display presentation latency, or missed refreshes under real clients; those require live compositor instrumentation (Section 4.5).

---

## 4. Recommendations for Wave 1+ Rendering

### 4.1 Recommended First Renderer Change (B1)

Implement **damage-aware per-client dimming + presentation-time / render-timer instrumentation on plain wlroots 0.21 `wlr_scene`**:

1. Add a per-client `struct wlr_scene_rect *dim` child inside `c->scene` placed above `c->scene_surface` (and below `c->border[0..3]` or sized to the client interior `geom.width - 2*bw` by `geom.height - 2*bw`).
2. Keep `dim` **disabled** (`wlr_scene_node_set_enabled(&c->dim->node, 0)`) when unfocused dimming is disabled, when `c` is focused/fullscreen, or when dim alpha is `0.0`. Enabling/updating it only on focus/layout/animation changes lets `wlr_scene` damage only the affected client rectangle and preserves direct scanout for fullscreen clients.
3. Attach `wlr_output->events.present` per `Monitor` and optional `wlr_scene_timer` capture in `rendermon()` (behind a debug/profiling toggle) to collect real frame-pacing baselines before adding motion animations in B2.
4. Promote `prototypes/render/anim.[ch]` into `src/render/` (via lead-reviewed integration in L1/B1) to drive smooth dim fade-in/out with a configurable `duration_ms = 0` instant fallback.

**Why start here:** zero external dependencies, works identically on GLES2, Vulkan, and headless Pixman (`C0` smoke tests stay green), touches no configure/transaction timing, and isolates dimming from `c->image_capture_scene` automatically.

### 4.2 Fallback Without SceneFX (Plain wlroots Path)

Keep plain wlroots 0.21 `wlr_scene` + `wlr_renderer_autocreate` as a permanently maintained first-class path:

| Feature (M5) | Plain wlroots 0.21 implementation | Needs SceneFX / custom GLES2? |
| --- | --- | --- |
| Unfocused dimming & window opacity | Per-client `wlr_scene_rect` overlay + `wlr_scene_buffer_set_opacity()` | No |
| Solid borders & focus highlights | Existing 4x `wlr_scene_rect` (`c->border[0..3]`) | No |
| Smooth window move / scroll / fade animations | `wlr_scene_node_set_position()`, `wlr_scene_subsurface_tree_set_clip()`, `wlr_scene_buffer_set_opacity()`, bounded snapshot morph | No |
| Gradient borders & soft drop shadows | Optional cached CPU/Pixman-generated 9-slice or border `wlr_scene_buffer`s (rebuilt only on size/color change, damage-tracked by `wlr_scene`) | Optional (shaders faster if dynamic, not required) |
| Rounded window corners (clipping client content) | Rectangular fallback on plain wlroots; rounded border mask only approximates opaque backgrounds | Yes (shader alpha mask or SceneFX) |
| Real-time backdrop blur | Disabled / translucent tint fallback on plain wlroots | Yes (multi-pass GPU shader / SceneFX) |

This guarantees full usability on Pixman (headless tests/VMs), Vulkan, and GLES2 without being blocked on SceneFX porting to wlroots 0.21.

### 4.3 Lifetime Rules for Retained Buffers

Every retained `wlr_scene_buffer` holds a `wlr_buffer_lock()` on a client buffer, consuming SHM/VRAM and reducing the client's available swapchain slots. All retained buffers must obey strict single-owner rules:

1. **Resize snapshot (`c->snapshot`):** owned by `Client`, child of `c->scene`. Destroyed in `applygeom()`, `unmapnotify()`, `locksession()`, or output disable. Lifetime bounded by `TRANSACTION_TIMEOUT` (100 ms).
2. **Unmap ghosts (`ghosts`):** owned by transaction/ghost manager, `node->data = NULL` (never store raw `Client *` in an unmapped ghost so `xytonode()` cannot UAF). Destroyed in `transactionapply()`, `locksession()`, or `cleanup()`.
3. **Animation snapshots (future B2):** stored separately from `c->snapshot` so a new resize transaction does not leak or double-destroy it. Bound duration strictly (`<= 500 ms` default, hard cap `ANIM_MAX_DURATION_NS`). Must be destroyed immediately on:
   - animation completion (`status == ANIM_FINISHED`),
   - cancellation (`anim_cancel`),
   - client `unmapnotify` / `destroynotify`,
   - `locksession()` (instant snap),
   - `cleanupmon()` / output disable,
   - `gpureset()` (`drw->events.lost`).
4. **Churn cap:** enforce a bounded maximum number of simultaneous retained animation snapshots (e.g. per-output cap; oldest or excess animations fall back to zero-duration snap) so rapid window open/close churn cannot exhaust client buffer pools or memory.

### 4.4 Session Lock and Capture Exclusions

- **Session lock (`locksession()` / `locked == 1`):**
  1. Immediately cancel all active animations with `ANIM_CANCEL_SNAP_TARGET` and destroy all animation snapshots and `ghosts`.
  2. Dismiss any overview/preview scene trees immediately.
  3. Gate animation ticking in `rendermon()` on `!locked` so no desktop animation advances or schedules frames behind `layers[LyrBlock]`.
  4. Never animate across lock entry; unlock starts from settled committed geometry.
- **Capture paths and privacy (preparing for M6):**
  1. **Foreign toplevel capture (`c->image_capture_scene`):** already separate from main `scene`. Compositor decorations, dim overlays, animation offsets, and overview thumbnails live in `scene` and will not leak into per-window capture. When M6 privacy flags are added, `capturerequest()` must fail closed (refuse/reject requests for private clients, and tear down any existing `image_capture_source` when a client becomes private).
  2. **Output capture (`wlr_screencopy_v1`, `wlr_export_dmabuf_v1`, `wlr_ext_output_image_capture_source_manager_v1`):** currently read the raw output buffer. Any visible private client, unmap ghost, animation snapshot, or overview thumbnail in `scene` would be captured. Therefore:
     - Private-marked clients must **never** create retained ghosts, animation snapshots, or cached overview thumbnails (force zero-duration snap on transitions).
     - Before claiming capture privacy in M6, either refuse output capture when private windows are mapped/visible or render output capture from a filtered scene pass that omits private subtrees, and document the deprecation of `wlr_screencopy_v1`.
  3. **Locked sessions:** never create or update preview/overview thumbnails while `locked == 1`.

### 4.5 Live Compositor Measurement Points

To distinguish real frame performance from standalone math tests (and support `PLAN.md`'s benchmark protocol), instrument five concrete points in Wave 1–2:

1. **Transaction latency & timeouts:** monotonic timestamps at `arrange()` entry, `transactionschedule()`, and `transactionapply()`; counters for `transactiontimeout()` expirations and `late_serial` recoveries.
2. **CPU pre-render & GPU render time:** pass `struct wlr_scene_timer` in `wlr_scene_output_commit(m->scene_output, &opts)` (`wlr_scene.h:270-273, 577-585`) to record `timer.pre_render_duration` and `wlr_scene_timer_get_duration_ns(&timer)` (noting `-1` when unsupported, e.g., Pixman).
3. **Hardware/backend presentation & missed refreshes:** listen to `wlr_output->events.present` (`wlr_output.h:350-367`). Record `present.when - action_start_ns` (action-to-presentation latency), compare successive `present.when` deltas against `present.refresh` to count missed refreshes, and record `present.flags & WLR_OUTPUT_PRESENT_ZERO_COPY` to verify direct scanout is preserved when no effects/captures are active.
4. **Idle redraw check:** count `rendermon()` callbacks vs. actual `wlr_scene_output_commit()` calls over a static-desktop window; target is **0 commits/s** when no client or animation is active.
5. **Retained buffer watermark:** track active counts and peak values of `c->snapshot`, `ghosts.size`, and future animation snapshots across client churn tests.

### 4.6 Proposed Shared Interface Requests for Lead (L1 / B1)

No shared files were edited in B0. When the lead schedules B1/L1, the minimal proposed hooks in the compositor are:

- **`Monitor` (`dwl.c` / future `monitor.h`):** add `struct wl_listener present;` hooked to `wlr_output->events.present` (unlinked in `cleanupmon()`), storing `uint64_t last_present_ns` and `uint32_t refresh_ns`.
- **`Client` (`dwl.c` / future `client.h`):** add `struct wlr_scene_rect *dim;` (child of `c->scene`, created in `mapnotify()`, sized in `applygeom()`, automatically destroyed with `c->scene->node` in `unmapnotify()`).
- **Render timing module (`src/render/anim.[ch]`):** promote `prototypes/render/anim.[ch]` with the exact pure-C API (`anim_init`, `anim_start`, `anim_retarget`, `anim_sample`, `anim_cancel`, `anim_is_active`) and integrate its unit tests into `make check`.
