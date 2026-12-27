/*
 * Minimal plain wlroots 0.21 input-transparent tile drop-target preview
 * overlay (Task B1d).
 */
#include "preview.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

/* Accumulate a scene tree's layout-space origin even when nodes are disabled. */
static void
tree_layout_origin(const struct wlr_scene_tree *tree, int64_t *lx, int64_t *ly)
{
	int64_t ox = 0;
	int64_t oy = 0;
	const struct wlr_scene_node *cur = &tree->node;

	while (cur) {
		ox += cur->x;
		oy += cur->y;
		cur = cur->parent ? &cur->parent->node : NULL;
	}
	*lx = ox;
	*ly = oy;
}

bool
render_preview_init(struct render_preview *preview,
		struct wlr_scene_tree *parent, const float rgba[4])
{
	if (!preview)
		return false;

	memset(preview, 0, sizeof(*preview));
	return render_dim_init(&preview->overlay, parent, rgba);
}

bool
render_preview_show(struct render_preview *preview,
		int x, int y, int width, int height)
{
	int64_t ox, oy, rx, ry;
	int local_x, local_y;

	if (!preview || !preview->overlay.node || width <= 0 || height <= 0)
		return false;

	if (preview->overlay.node->node.parent) {
		tree_layout_origin(preview->overlay.node->node.parent, &ox, &oy);
	} else {
		ox = 0;
		oy = 0;
	}

	rx = (int64_t)x - ox;
	ry = (int64_t)y - oy;
	if (rx < INT_MIN || rx > INT_MAX || ry < INT_MIN || ry > INT_MAX)
		return false;

	local_x = (int)rx;
	local_y = (int)ry;

	if (preview->overlay.enabled
			&& preview->overlay.node->node.x == local_x
			&& preview->overlay.node->node.y == local_y
			&& preview->overlay.width == width
			&& preview->overlay.height == height)
		return true;

	if (!render_dim_set_box(&preview->overlay, local_x, local_y, width, height))
		return false;
	return render_dim_set_enabled(&preview->overlay, true);
}

void
render_preview_hide(struct render_preview *preview)
{
	if (!preview || !preview->overlay.node)
		return;
	render_dim_set_enabled(&preview->overlay, false);
}

void
render_preview_finish(struct render_preview *preview)
{
	if (!preview)
		return;
	render_dim_destroy(&preview->overlay);
}

bool
render_preview_visible(const struct render_preview *preview)
{
	return preview && preview->overlay.node && preview->overlay.node->node.enabled;
}
