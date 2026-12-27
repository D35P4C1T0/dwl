/*
 * Minimal plain wlroots 0.21 input-transparent tile drop-target preview
 * overlay (Task B1d), built on src/render/dim.[ch].
 *
 * Caller owns struct render_preview and supplies a dedicated parent
 * wlr_scene_tree positioned above client layers and below LyrBlock (lock).
 * Because render_dim uses an input-rejecting 1x1 wlr_scene_buffer, pointer
 * picking via wlr_scene_node_at() passes straight through the preview to
 * underlying clients without scene scans or per-motion node toggling.
 *
 * Lifetime:
 * - render_preview_init() attaches the overlay (initially hidden) to `parent`.
 * - render_preview_finish() destroys the overlay node and releases the 1x1
 *   buffer; safe to call repeatedly or after `parent` is destroyed.
 */
#ifndef DWL_RENDER_PREVIEW_H
#define DWL_RENDER_PREVIEW_H

#include <stdbool.h>
#include <wlr/types/wlr_scene.h>
#include "dim.h"

struct render_preview {
	struct render_dim overlay;
};

/* Initialize a hidden preview overlay inside `parent` with straight RGBA
 * channels in [0.0f, 1.0f]. Returns false on invalid arguments or allocation
 * failure, leaving `preview` safe for hide/finish. */
bool render_preview_init(struct render_preview *preview,
		struct wlr_scene_tree *parent, const float rgba[4]);

/* Show or move the preview at absolute layout coordinates (x, y, width, height).
 * Rejects uninitialized previews, non-positive dimensions, or out-of-range
 * relative coordinates without mutating state. */
bool render_preview_show(struct render_preview *preview,
		int x, int y, int width, int height);

/* Hide the preview overlay. Safe no-op on NULL, uninitialized, or finished state. */
void render_preview_hide(struct render_preview *preview);

/* Destroy the preview overlay and release its 1x1 buffer. Safe to call
 * repeatedly or after the parent scene tree has already been destroyed. */
void render_preview_finish(struct render_preview *preview);

/* Return true when the preview scene node is currently live and enabled. */
bool render_preview_visible(const struct render_preview *preview);

#endif /* DWL_RENDER_PREVIEW_H */
