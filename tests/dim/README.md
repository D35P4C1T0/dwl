# Input-Transparent Dim Overlay Helper (Task B1b)

Plain wlroots 0.21 dim overlay (`src/render/dim.[ch]`) using an immutable 1x1 `DRM_FORMAT_ARGB8888` `wlr_buffer` on a `wlr_scene_buffer` whose `point_accepts_input` callback always returns `false`.

## Why not `wlr_scene_rect`?

Verified in `test_dim.c` (`test_rect_blocks_picking_control`): a translucent `wlr_scene_rect` placed above a client surface unconditionally wins `wlr_scene_node_at()`, which causes `xytonode()` in `dwl.c` to see `WLR_SCENE_NODE_RECT` instead of the client's `WLR_SCENE_NODE_BUFFER` and drop pointer targeting. Setting `point_accepts_input` on a scaled 1x1 `wlr_scene_buffer` lets `wlr_scene_node_at()` pass straight through with exact local coordinates, zero scene scans, and zero node toggling per pointer event.

## Running Tests

Requires the pinned wlroots 0.21 private prefix (`$HOME/.local/opt/wlroots-0.21`):

```sh
make -C tests/dim test
make -C tests/dim test-sanitizers
make -C tests/dim clean
```

## Lifetime, Snapshot, and Capture Limitations

- **Buffer ownership:** `render_dim_init()` attaches the 1x1 `wlr_buffer` to `dim->node` and immediately calls `wlr_buffer_drop()`. The `wlr_scene_buffer` lock is the sole owner; destroying either `dim` via `render_dim_destroy()` or the parent client `wlr_scene_tree` (as in `unmapnotify()`) automatically unlocks and frees the 1x1 buffer and unlinks `dim->node_destroy`.
- **Direct scanout & damage:** The scene node stays disabled whenever `!enabled`, `alpha == 0.0f`, or `width == 0 || height == 0`, so focused, fullscreen, or zero-interior clients incur zero overdraw, zero extra damage, and preserve direct scanout.
- **Unmap ghosts (`dwl.c:snapshot()`):** `snapshot()` clones enabled `WLR_SCENE_NODE_BUFFER` children of `c->scene` into unmap ghosts without copying `point_accepts_input`. When wiring into `dwl.c`, either disable `render_dim_set_enabled(&c->dim, false)` before `snapshot(&c->scene->node, ...)` in `unmapnotify()` (recommended, since ghosts are short-lived) or copy `buffer->point_accepts_input = src->point_accepts_input` inside `snapshot()`.
- **Capture paths:**
  - **Foreign toplevel capture (`c->image_capture_scene`):** unaffected — `c->dim` lives in `c->scene`, so per-window captures stay undimmed.
  - **Output capture (`wlr_screencopy_v1`, `wlr_export_dmabuf_v1`, `wlr_ext_output_image_capture_source_manager_v1`):** reads the composited output buffer, so enabled dimming is visible in full-output captures.
  - **Session lock:** `layers[LyrBlock]` sits above `LyrTile`/`LyrFloat`; dimming stays beneath the lock surface and does not interact with lock input.
- **Stacking order:** Place `c->dim.node` inside `c->scene` above `c->scene_surface` (and below `c->border[0..3]`, or sized strictly to the interior `(c->bw, c->bw, c->geom.width - 2*c->bw, c->geom.height - 2*c->bw)`).
