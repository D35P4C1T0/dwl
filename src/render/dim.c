/*
 * Plain wlroots 0.21 input-transparent dim overlay helper (Task B1b).
 */
#include "dim.h"

#include <drm_fourcc.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wlr/interfaces/wlr_buffer.h>

struct dim_pixel_buffer {
	struct wlr_buffer base;
	uint8_t argb8888[4]; /* little-endian B, G, R, A */
};

static bool
dim_point_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy)
{
	(void)buffer;
	(void)sx;
	(void)sy;
	return false;
}

static void
dim_pixel_buffer_destroy(struct wlr_buffer *wlr_buffer)
{
	struct dim_pixel_buffer *buf = wl_container_of(wlr_buffer, buf, base);

	wlr_buffer_finish(wlr_buffer);
	free(buf);
}

static bool
dim_pixel_buffer_begin_data_ptr_access(struct wlr_buffer *wlr_buffer,
		uint32_t flags, void **data, uint32_t *format, size_t *stride)
{
	struct dim_pixel_buffer *buf = wl_container_of(wlr_buffer, buf, base);

	if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE)
		return false;

	*data = buf->argb8888;
	*format = DRM_FORMAT_ARGB8888;
	*stride = sizeof(buf->argb8888);
	return true;
}

static void
dim_pixel_buffer_end_data_ptr_access(struct wlr_buffer *wlr_buffer)
{
	(void)wlr_buffer;
}

static const struct wlr_buffer_impl dim_pixel_buffer_impl = {
	.destroy = dim_pixel_buffer_destroy,
	.begin_data_ptr_access = dim_pixel_buffer_begin_data_ptr_access,
	.end_data_ptr_access = dim_pixel_buffer_end_data_ptr_access,
};

static bool
unit_float_valid(float v)
{
	return isfinite(v) && v >= 0.0f && v <= 1.0f;
}

static uint8_t
unit_to_u8(float v)
{
	long scaled = lroundf(v * 255.0f);

	if (scaled <= 0)
		return 0;
	if (scaled >= 255)
		return 255;
	return (uint8_t)scaled;
}

static struct wlr_buffer *
dim_pixel_buffer_create(float r, float g, float b)
{
	struct dim_pixel_buffer *buf = calloc(1, sizeof(*buf));

	if (!buf)
		return NULL;

	wlr_buffer_init(&buf->base, &dim_pixel_buffer_impl, 1, 1);
	buf->argb8888[0] = unit_to_u8(b);
	buf->argb8888[1] = unit_to_u8(g);
	buf->argb8888[2] = unit_to_u8(r);
	buf->argb8888[3] = 0xff;
	return &buf->base;
}

static void
dim_sync_visibility(struct render_dim *dim)
{
	bool show = dim->enabled && dim->alpha > 0.0f
		&& dim->width > 0 && dim->height > 0;

	wlr_scene_node_set_enabled(&dim->node->node, show);
}

static void
dim_handle_node_destroy(struct wl_listener *listener, void *data)
{
	struct render_dim *dim = wl_container_of(listener, dim, node_destroy);

	(void)data;
	wl_list_remove(&dim->node_destroy.link);
	wl_list_init(&dim->node_destroy.link);
	dim->node = NULL;
	dim->width = 0;
	dim->height = 0;
	dim->enabled = false;
}

bool
render_dim_init(struct render_dim *dim, struct wlr_scene_tree *parent,
		const float rgba[4])
{
	struct wlr_buffer *pixel_buf;
	struct wlr_scene_buffer *scene_buf;

	if (!dim)
		return false;

	memset(dim, 0, sizeof(*dim));
	wl_list_init(&dim->node_destroy.link);

	if (!parent || !rgba || !unit_float_valid(rgba[0])
			|| !unit_float_valid(rgba[1]) || !unit_float_valid(rgba[2])
			|| !unit_float_valid(rgba[3]))
		return false;

	pixel_buf = dim_pixel_buffer_create(rgba[0], rgba[1], rgba[2]);
	if (!pixel_buf)
		return false;

	scene_buf = wlr_scene_buffer_create(parent, pixel_buf);
	/* Transfer sole ownership of the 1x1 buffer to the scene_buffer lock. */
	wlr_buffer_drop(pixel_buf);
	if (!scene_buf)
		return false;

	scene_buf->point_accepts_input = dim_point_accepts_input;
	wlr_scene_buffer_set_filter_mode(scene_buf, WLR_SCALE_FILTER_NEAREST);
	wlr_scene_buffer_set_opacity(scene_buf, rgba[3]);
	wlr_scene_node_set_enabled(&scene_buf->node, false);

	dim->node = scene_buf;
	dim->alpha = rgba[3];
	dim->node_destroy.notify = dim_handle_node_destroy;
	wl_signal_add(&scene_buf->node.events.destroy, &dim->node_destroy);
	return true;
}

bool
render_dim_set_box(struct render_dim *dim, int x, int y,
		int width, int height)
{
	if (!dim || !dim->node || width < 0 || height < 0)
		return false;

	dim->width = width;
	dim->height = height;
	wlr_scene_node_set_position(&dim->node->node, x, y);
	if (width > 0 && height > 0)
		wlr_scene_buffer_set_dest_size(dim->node, width, height);
	dim_sync_visibility(dim);
	return true;
}

bool
render_dim_set_alpha(struct render_dim *dim, float alpha)
{
	if (!dim || !dim->node || !unit_float_valid(alpha))
		return false;

	dim->alpha = alpha;
	wlr_scene_buffer_set_opacity(dim->node, alpha);
	dim_sync_visibility(dim);
	return true;
}

bool
render_dim_set_enabled(struct render_dim *dim, bool enabled)
{
	if (!dim || !dim->node)
		return false;

	dim->enabled = enabled;
	dim_sync_visibility(dim);
	return true;
}

void
render_dim_destroy(struct render_dim *dim)
{
	struct wlr_scene_buffer *node;

	if (!dim || !dim->node)
		return;

	node = dim->node;
	/* Node destruction invokes dim_handle_node_destroy, unlinking listener
	 * and clearing dim->node cleanly. */
	wlr_scene_node_destroy(&node->node);
}
