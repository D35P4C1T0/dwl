/*
 * Standalone wlroots 0.21 scene hit-passthrough and lifetime tests for
 * src/render/dim.c (Task B1b).
 */
#include "dim.h"

#include <drm_fourcc.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wlr/interfaces/wlr_buffer.h>

static int g_checks = 0;
static int g_failures = 0;

static void
check(int cond, const char *desc, int line)
{
	g_checks++;
	if (!cond) {
		fprintf(stderr, "FAIL [line %d]: %s\n", line, desc);
		g_failures++;
	}
}

#define CHECK(cond, desc) check((cond), (desc), __LINE__)

/* Minimal dummy buffer to represent an underlying client surface buffer. */
struct test_buffer {
	struct wlr_buffer base;
};

static void
test_buffer_destroy(struct wlr_buffer *wlr_buffer)
{
	struct test_buffer *buf = wl_container_of(wlr_buffer, buf, base);

	wlr_buffer_finish(wlr_buffer);
	free(buf);
}

static const struct wlr_buffer_impl test_buffer_impl = {
	.destroy = test_buffer_destroy,
};

static struct wlr_buffer *
test_buffer_create(int width, int height)
{
	struct test_buffer *buf = calloc(1, sizeof(*buf));

	if (!buf)
		return NULL;
	wlr_buffer_init(&buf->base, &test_buffer_impl, width, height);
	return &buf->base;
}

/* Underlying buffer with an input hole at [0, 20) x [0, 20) to prove nested
 * input-region transparency also composes cleanly beneath the dim overlay. */
static bool
client_point_accepts_input(struct wlr_scene_buffer *buffer, double *sx, double *sy)
{
	(void)buffer;
	return !(*sx < 20.0 && *sy < 20.0);
}

struct destroy_spy {
	struct wl_listener listener;
	int count;
};

static void
spy_notify(struct wl_listener *listener, void *data)
{
	struct destroy_spy *spy = wl_container_of(listener, spy, listener);

	(void)data;
	wl_list_remove(&spy->listener.link);
	spy->count++;
}

/* 1. Control check: confirm plain wlr_scene_rect blocks wlr_scene_node_at(). */
static void
test_rect_blocks_picking_control(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *client = wlr_scene_tree_create(&scene->tree);
	struct wlr_buffer *cbuf = test_buffer_create(200, 100);
	struct wlr_scene_buffer *surface_buf = wlr_scene_buffer_create(client, cbuf);
	const float translucent[4] = { 0.0f, 0.0f, 0.0f, 0.25f };
	struct wlr_scene_rect *blocking_rect =
			wlr_scene_rect_create(client, 200, 100, translucent);
	struct wlr_scene_node *hit;
	double nx = 0.0, ny = 0.0;

	wlr_buffer_drop(cbuf);
	CHECK(scene && client && surface_buf && blocking_rect, "control scene created");

	hit = wlr_scene_node_at(&scene->tree.node, 50.0, 50.0, &nx, &ny);
	CHECK(hit == &blocking_rect->node && hit->type == WLR_SCENE_NODE_RECT,
			"control: translucent wlr_scene_rect intercepts wlr_scene_node_at");

	wlr_scene_node_destroy(&scene->tree.node);
}

/* 2. Hit passthrough, coordinate preservation, resize, disable, and buffer data. */
static void
test_dim_passthrough_resize_and_disable(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *bg_tree = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *client_tree = wlr_scene_tree_create(&scene->tree);
	struct wlr_buffer *bg_buf_raw = test_buffer_create(600, 400);
	struct wlr_buffer *fg_buf_raw = test_buffer_create(200, 100);
	struct wlr_scene_buffer *bg_buf = wlr_scene_buffer_create(bg_tree, bg_buf_raw);
	struct wlr_scene_buffer *fg_buf = wlr_scene_buffer_create(client_tree, fg_buf_raw);
	const float border_color[4] = { 0.2f, 0.2f, 0.2f, 1.0f };
	struct wlr_scene_rect *top_border =
			wlr_scene_rect_create(client_tree, 204, 2, border_color);
	const float dim_rgba[4] = { 0.1f, 0.2f, 0.3f, 0.35f };
	struct render_dim dim;
	struct wlr_scene_node *hit;
	double nx = -1.0, ny = -1.0;
	void *ptr = NULL;
	uint32_t fmt = 0;
	size_t stride = 0;

	wlr_buffer_drop(bg_buf_raw);
	wlr_buffer_drop(fg_buf_raw);
	CHECK(scene && bg_buf && fg_buf && top_border, "scene nodes allocated");

	/* Layout: client_tree at (50, 40), interior surface offset by bw=2. */
	wlr_scene_node_set_position(&client_tree->node, 50, 40);
	wlr_scene_node_set_position(&fg_buf->node, 2, 2);
	fg_buf->point_accepts_input = client_point_accepts_input;

	/* Create dim overlay ABOVE fg_buf and top_border in client_tree. */
	CHECK(render_dim_init(&dim, client_tree, dim_rgba), "dim_init succeeds");
	CHECK(dim.node != NULL && !dim.node->node.enabled, "dim starts disabled");
	CHECK(dim.node->filter_mode == WLR_SCALE_FILTER_NEAREST, "nearest filter set");

	/* Verify 1x1 backing pixel buffer format, bytes, and write rejection. */
	CHECK(dim.node->buffer != NULL && dim.node->buffer->width == 1
			&& dim.node->buffer->height == 1, "1x1 backing buffer attached");
	CHECK(!wlr_buffer_begin_data_ptr_access(dim.node->buffer,
			WLR_BUFFER_DATA_PTR_ACCESS_WRITE, &ptr, &fmt, &stride),
			"backing buffer rejects write access");
	CHECK(wlr_buffer_begin_data_ptr_access(dim.node->buffer,
			WLR_BUFFER_DATA_PTR_ACCESS_READ, &ptr, &fmt, &stride),
			"backing buffer supports read access");
	CHECK(fmt == DRM_FORMAT_ARGB8888 && stride == 4, "ARGB8888 stride 4");
	if (ptr) {
		const uint8_t *px = ptr;
		CHECK(px[0] == 77 && px[1] == 51 && px[2] == 26 && px[3] == 255,
				"little-endian ARGB8888 bytes match RGB + opaque alpha");
	}
	wlr_buffer_end_data_ptr_access(dim.node->buffer);

	/* Enable with interior box (2, 2, 200, 100). */
	CHECK(render_dim_set_box(&dim, 2, 2, 200, 100), "set initial box");
	CHECK(render_dim_set_enabled(&dim, true), "enable dim");
	CHECK(dim.node->node.enabled, "dim node enabled when alpha>0 and box non-empty");
	CHECK(dim.node->dst_width == 200 && dim.node->dst_height == 100, "dest size 200x100");
	CHECK(fabsf(dim.node->opacity - 0.35f) < 1e-6f, "opacity matches 0.35");

	/* Hit interior point -> MUST pass straight through dim to fg_buf! */
	hit = wlr_scene_node_at(&scene->tree.node, 50.0 + 2.0 + 123.5, 40.0 + 2.0 + 45.25,
			&nx, &ny);
	CHECK(hit == &fg_buf->node, "wlr_scene_node_at passes through dim to underlying buffer");
	CHECK(fabs(nx - 123.5) < 1e-9 && fabs(ny - 45.25) < 1e-9,
			"underlying local coordinates preserved exactly");
	CHECK(dim.node->node.enabled, "dim stays enabled (no toggling during picking)");

	/* Hit underlying input hole [0,20)x[0,20) -> passes through both dim and fg_buf to bg_buf. */
	hit = wlr_scene_node_at(&scene->tree.node, 50.0 + 2.0 + 5.0, 40.0 + 2.0 + 5.0,
			&nx, &ny);
	CHECK(hit == &bg_buf->node, "passes through dim and client hole to background buffer");
	CHECK(fabs(nx - 57.0) < 1e-9 && fabs(ny - 47.0) < 1e-9,
			"background local coordinates exact");

	/* Hit border outside dim interior -> still hits top_border. */
	hit = wlr_scene_node_at(&scene->tree.node, 50.0 + 10.0, 40.0 + 1.0, &nx, &ny);
	CHECK(hit == &top_border->node, "border outside dim interior still picks normally");

	/* Resize both underlying buffer and dim overlay to 400x300. */
	wlr_scene_buffer_set_dest_size(fg_buf, 400, 300);
	CHECK(render_dim_set_box(&dim, 4, 4, 400, 300), "resize dim to 400x300");
	CHECK(dim.node->node.x == 4 && dim.node->node.y == 4, "position updated");
	CHECK(dim.node->dst_width == 400 && dim.node->dst_height == 300, "resized dest 400x300");
	hit = wlr_scene_node_at(&scene->tree.node, 50.0 + 2.0 + 350.0, 40.0 + 2.0 + 250.0,
			&nx, &ny);
	CHECK(hit == &fg_buf->node, "passthrough holds across resized interior");

	/* Zero width/height disables node so wlroots never draws a 1x1 native pixel. */
	CHECK(render_dim_set_box(&dim, 2, 2, 0, 100), "zero width accepted");
	CHECK(!dim.node->node.enabled, "zero width disables scene node");
	CHECK(render_dim_set_box(&dim, 2, 2, 200, 0), "zero height accepted");
	CHECK(!dim.node->node.enabled, "zero height disables scene node");
	CHECK(render_dim_set_box(&dim, 2, 2, 200, 100), "non-empty box restores visibility");
	CHECK(dim.node->node.enabled, "re-enabled after restoring non-empty box");

	/* Alpha == 0 disables node; non-zero restores it. */
	CHECK(render_dim_set_alpha(&dim, 0.0f), "alpha 0 accepted");
	CHECK(!dim.node->node.enabled, "alpha 0 disables scene node");
	CHECK(render_dim_set_alpha(&dim, 0.5f), "alpha 0.5 accepted");
	CHECK(dim.node->node.enabled && fabsf(dim.node->opacity - 0.5f) < 1e-6f,
			"alpha 0.5 re-enables scene node");

	/* Explicit disable & re-enable. */
	CHECK(render_dim_set_enabled(&dim, false), "disable dim");
	CHECK(!dim.node->node.enabled, "node disabled");
	CHECK(render_dim_set_enabled(&dim, true), "re-enable dim");
	CHECK(dim.node->node.enabled, "node re-enabled");

	wlr_scene_node_destroy(&scene->tree.node);
}

/* 3. Destruction paths (explicit destroy AND parent-first destroy) + buffer release. */
static void
test_destruction_and_lifetimes(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *tree_a = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *tree_b = wlr_scene_tree_create(&scene->tree);
	const float rgba[4] = { 0.0f, 0.0f, 0.0f, 0.25f };
	struct render_dim dim_a, dim_b;
	struct destroy_spy spy_a = {0}, spy_b = {0};

	/* Path A: explicit render_dim_destroy() releases buffer and clears state. */
	CHECK(render_dim_init(&dim_a, tree_a, rgba), "init dim_a");
	spy_a.listener.notify = spy_notify;
	wl_signal_add(&dim_a.node->buffer->events.destroy, &spy_a.listener);
	render_dim_destroy(&dim_a);
	CHECK(dim_a.node == NULL, "dim_a.node cleared on explicit destroy");
	CHECK(spy_a.count == 1, "dim_a 1x1 wlr_buffer destroyed exactly once");
	render_dim_destroy(&dim_a); /* idempotent */
	CHECK(!render_dim_set_enabled(&dim_a, true), "set_enabled fails after destroy");
	CHECK(!render_dim_set_box(&dim_a, 0, 0, 10, 10), "set_box fails after destroy");
	CHECK(!render_dim_set_alpha(&dim_a, 0.2f), "set_alpha fails after destroy");

	/* Path B: parent tree destroyed first (mirrors unmapnotify destroying c->scene). */
	CHECK(render_dim_init(&dim_b, tree_b, rgba), "init dim_b");
	spy_b.listener.notify = spy_notify;
	wl_signal_add(&dim_b.node->buffer->events.destroy, &spy_b.listener);
	wlr_scene_node_destroy(&tree_b->node);
	CHECK(dim_b.node == NULL, "dim_b.node cleared automatically on parent destroy");
	CHECK(spy_b.count == 1, "dim_b 1x1 wlr_buffer destroyed when parent tree dies");
	render_dim_destroy(&dim_b); /* safe no-op after parent destroy */

	wlr_scene_node_destroy(&scene->tree.node);
}

/* 4. Invalid argument and boundary checks. */
static void
test_invalid_inputs(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *tree = wlr_scene_tree_create(&scene->tree);
	struct render_dim dim;
	const float ok[4] = { 0.0f, 0.0f, 0.0f, 0.3f };
	const float bad_hi[4] = { 1.1f, 0.0f, 0.0f, 0.3f };
	const float bad_lo[4] = { 0.0f, -0.1f, 0.0f, 0.3f };
	const float bad_nan[4] = { 0.0f, 0.0f, 0.0f, NAN };
	const float bad_inf[4] = { 0.0f, 0.0f, INFINITY, 0.3f };

	CHECK(!render_dim_init(NULL, tree, ok), "reject NULL dim");
	CHECK(!render_dim_init(&dim, NULL, ok), "reject NULL parent");
	CHECK(!render_dim_init(&dim, tree, NULL), "reject NULL rgba");
	CHECK(!render_dim_init(&dim, tree, bad_hi), "reject channel > 1");
	CHECK(!render_dim_init(&dim, tree, bad_lo), "reject channel < 0");
	CHECK(!render_dim_init(&dim, tree, bad_nan), "reject NaN alpha");
	CHECK(!render_dim_init(&dim, tree, bad_inf), "reject Inf channel");

	CHECK(render_dim_init(&dim, tree, ok), "valid init after failures");
	CHECK(render_dim_set_box(&dim, 1, 2, 100, 50), "set valid box");
	CHECK(render_dim_set_enabled(&dim, true), "enable");
	CHECK(!render_dim_set_box(&dim, 1, 2, -1, 50), "reject negative width");
	CHECK(!render_dim_set_box(&dim, 1, 2, 100, -5), "reject negative height");
	CHECK(dim.width == 100 && dim.height == 50 && dim.node->node.enabled,
			"rejected box leaves state intact");
	CHECK(!render_dim_set_alpha(&dim, -0.01f), "reject negative alpha");
	CHECK(!render_dim_set_alpha(&dim, 1.01f), "reject alpha > 1");
	CHECK(!render_dim_set_alpha(&dim, NAN), "reject NaN alpha update");
	CHECK(fabsf(dim.alpha - 0.3f) < 1e-6f, "rejected alpha leaves state intact");

	render_dim_destroy(NULL);
	render_dim_destroy(&dim);
	wlr_scene_node_destroy(&scene->tree.node);
}

int
main(void)
{
	test_rect_blocks_picking_control();
	test_dim_passthrough_resize_and_disable();
	test_destruction_and_lifetimes();
	test_invalid_inputs();

	printf("tests/dim/test_dim: %d checks, %d failures\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
