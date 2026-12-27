/*
 * Plain wlroots 0.21 input-transparent dim overlay helper (Task B1b).
 *
 * Uses a 1x1 immutable DRM_FORMAT_ARGB8888 wlr_buffer attached to a
 * wlr_scene_buffer with an input-rejecting point_accepts_input callback so
 * wlr_scene_node_at() passes straight through to underlying client surfaces
 * without scene scans or per-mouse-event node toggling.
 *
 * Lifetime:
 * - Caller embeds struct render_dim (e.g. inside Client) and calls
 *   render_dim_init() with the client's scene tree.
 * - The 1x1 backing wlr_buffer is immediately dropped after attachment, so the
 *   wlr_scene_buffer is its sole owner.
 * - Both explicit render_dim_destroy() and parent wlr_scene_node_destroy()
 *   cleanly unlink the destroy listener and release the backing buffer.
 */
#ifndef DWL_RENDER_DIM_H
#define DWL_RENDER_DIM_H

#include <stdbool.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_scene.h>

struct render_dim {
	struct wlr_scene_buffer *node;
	struct wl_listener node_destroy;
	int width;
	int height;
	float alpha;
	bool enabled;
};

/* Create an input-transparent dim overlay in `parent` (starts disabled until
 * enabled with non-empty box and alpha > 0). `rgba` holds non-premultiplied
 * color channels in [0.0f, 1.0f]; rgba[3] sets the initial dim opacity. */
bool render_dim_init(struct render_dim *dim, struct wlr_scene_tree *parent,
		const float rgba[4]);

/* Update overlay position and interior size in parent-local coordinates.
 * Rejects negative dimensions without mutating state. A 0 width or height
 * disables the scene node so wlroots never falls back to a 1x1 native draw. */
bool render_dim_set_box(struct render_dim *dim, int x, int y,
		int width, int height);

/* Update dim opacity in [0.0f, 1.0f] without reallocating the 1x1 buffer. */
bool render_dim_set_alpha(struct render_dim *dim, float alpha);

/* Enable or disable the overlay (effective visibility requires enabled &&
 * alpha > 0 && width > 0 && height > 0). */
bool render_dim_set_enabled(struct render_dim *dim, bool enabled);

/* Destroy the overlay node (if still alive) and unlink listeners. Safe to call
 * repeatedly or after parent tree destruction. */
void render_dim_destroy(struct render_dim *dim);

#endif /* DWL_RENDER_DIM_H */
