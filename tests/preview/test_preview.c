/*
 * Standalone wlroots 0.21 scene tests for src/render/preview.c (Task B1d).
 *
 * Covers input-transparent picking passthrough above clients and below lock,
 * absolute coordinate placement and movement (including offset parents and
 * negative monitor origins), hiding, explicit/parent-first cleanup, and safe
 * failure on invalid inputs.
 */
#include "preview.h"

#include <limits.h>
#include <math.h>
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

struct dummy_buffer {
	struct wlr_buffer base;
};

static void
dummy_buffer_destroy(struct wlr_buffer *wlr_buffer)
{
	struct dummy_buffer *buf = wl_container_of(wlr_buffer, buf, base);

	wlr_buffer_finish(wlr_buffer);
	free(buf);
}

static const struct wlr_buffer_impl dummy_buffer_impl = {
	.destroy = dummy_buffer_destroy,
};

static struct wlr_buffer *
dummy_buffer_create(int width, int height)
{
	struct dummy_buffer *buf = calloc(1, sizeof(*buf));

	if (!buf)
		return NULL;
	wlr_buffer_init(&buf->base, &dummy_buffer_impl, width, height);
	return &buf->base;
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

/* 1. Picking passthrough above clients, lock precedence in LyrBlock, movement, hiding. */
static void
test_picking_movement_and_hiding(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *lyr_tile = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *lyr_preview = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *lyr_block = wlr_scene_tree_create(&scene->tree);
	struct wlr_buffer *raw_a = dummy_buffer_create(600, 700);
	struct wlr_buffer *raw_b = dummy_buffer_create(650, 700);
	struct wlr_scene_buffer *client_a = wlr_scene_buffer_create(lyr_tile, raw_a);
	struct wlr_scene_buffer *client_b = wlr_scene_buffer_create(lyr_tile, raw_b);
	const float lock_color[4] = { 0.1f, 0.1f, 0.1f, 1.0f };
	struct wlr_scene_rect *lock_bg = wlr_scene_rect_create(lyr_block, 1920, 1080, lock_color);
	const float preview_rgba[4] = { 0.0f, 0.33f, 0.47f, 0.35f };
	struct render_preview preview;
	struct wlr_scene_node *hit;
	double nx = 0.0, ny = 0.0;
	int lx = 0, ly = 0;

	wlr_buffer_drop(raw_a);
	wlr_buffer_drop(raw_b);
	CHECK(scene && lyr_tile && lyr_preview && lyr_block && client_a && client_b && lock_bg,
			"layered scene created");

	wlr_scene_node_set_position(&client_a->node, 10, 20);
	wlr_scene_node_set_position(&client_b->node, 620, 20);
	wlr_scene_node_set_enabled(&lock_bg->node, false);

	/* Ensure dedicated preview tree sits strictly above clients and below lock. */
	wlr_scene_node_place_below(&lyr_preview->node, &lyr_block->node);

	CHECK(render_preview_init(&preview, lyr_preview, preview_rgba), "preview init");
	CHECK(!render_preview_visible(&preview), "starts hidden");

	/* Show over client_a: picking MUST pass through to client_a with exact coords. */
	CHECK(render_preview_show(&preview, 10, 20, 600, 700), "show over client_a");
	CHECK(render_preview_visible(&preview), "visible after show");
	CHECK(wlr_scene_node_coords(&preview.overlay.node->node, &lx, &ly)
			&& lx == 10 && ly == 20, "absolute coords match (10, 20)");
	CHECK(preview.overlay.node->dst_width == 600
			&& preview.overlay.node->dst_height == 700, "dest size 600x700");

	hit = wlr_scene_node_at(&scene->tree.node, 10.0 + 125.5, 20.0 + 230.25, &nx, &ny);
	CHECK(hit == &client_a->node, "picking passes through preview to client_a");
	CHECK(fabs(nx - 125.5) < 1e-9 && fabs(ny - 230.25) < 1e-9,
			"client_a local coordinates exact");
	CHECK(render_preview_visible(&preview), "preview remains enabled during picking");

	/* Idempotent re-show at same box succeeds without hiding. */
	CHECK(render_preview_show(&preview, 10, 20, 600, 700), "idempotent re-show");
	CHECK(render_preview_visible(&preview), "still visible after idempotent show");

	/* Move preview to client_b and verify updated bounds + picking passthrough. */
	CHECK(render_preview_show(&preview, 620, 20, 650, 700), "move to client_b");
	CHECK(wlr_scene_node_coords(&preview.overlay.node->node, &lx, &ly)
			&& lx == 620 && ly == 20, "absolute coords match (620, 20)");
	CHECK(preview.overlay.node->dst_width == 650
			&& preview.overlay.node->dst_height == 700, "dest size updated to 650x700");
	hit = wlr_scene_node_at(&scene->tree.node, 620.0 + 300.0, 20.0 + 400.0, &nx, &ny);
	CHECK(hit == &client_b->node, "picking passes through moved preview to client_b");
	CHECK(fabs(nx - 300.0) < 1e-9 && fabs(ny - 400.0) < 1e-9,
			"client_b local coordinates exact");

	/* Move to negative-origin monitor coordinates (multi-output layout). */
	CHECK(render_preview_show(&preview, -1280, -360, 640, 720), "move to negative monitor");
	CHECK(wlr_scene_node_coords(&preview.overlay.node->node, &lx, &ly)
			&& lx == -1280 && ly == -360, "negative absolute coords exact");

	/* Lock layer above preview takes precedence when enabled. */
	CHECK(render_preview_show(&preview, 620, 20, 650, 700), "move back inside lock area");
	wlr_scene_node_set_enabled(&lock_bg->node, true);
	hit = wlr_scene_node_at(&scene->tree.node, 700.0, 100.0, &nx, &ny);
	CHECK(hit == &lock_bg->node, "LyrBlock lock layer sits strictly above preview");
	wlr_scene_node_set_enabled(&lock_bg->node, false);

	/* Hide and re-show. */
	render_preview_hide(&preview);
	CHECK(!render_preview_visible(&preview), "hidden after hide()");
	render_preview_hide(&preview); /* idempotent */
	CHECK(!render_preview_visible(&preview), "stays hidden on repeated hide()");
	CHECK(render_preview_show(&preview, 10, 20, 300, 400), "re-show after hide");
	CHECK(render_preview_visible(&preview), "visible again after re-show");

	render_preview_finish(&preview);
	wlr_scene_node_destroy(&scene->tree.node);
}

/* 2. Offset parent tree still positions preview at exact absolute coordinates. */
static void
test_offset_parent_absolute_coords(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *parent = wlr_scene_tree_create(&scene->tree);
	const float rgba[4] = { 0.2f, 0.6f, 0.9f, 0.3f };
	struct render_preview preview;
	int lx = 0, ly = 0;

	wlr_scene_node_set_position(&parent->node, 100, 50);
	CHECK(render_preview_init(&preview, parent, rgba), "init under offset parent");
	CHECK(render_preview_show(&preview, 250, 175, 400, 300), "show at absolute (250, 175)");
	CHECK(preview.overlay.node->node.x == 150 && preview.overlay.node->node.y == 125,
			"local coords subtract parent origin");
	CHECK(wlr_scene_node_coords(&preview.overlay.node->node, &lx, &ly)
			&& lx == 250 && ly == 175, "resolved layout coords equal (250, 175)");

	render_preview_finish(&preview);
	wlr_scene_node_destroy(&scene->tree.node);
}

/* 3. Explicit finish and parent-first teardown release the 1x1 buffer cleanly. */
static void
test_cleanup_and_parent_destroy(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *tree_a = wlr_scene_tree_create(&scene->tree);
	struct wlr_scene_tree *tree_b = wlr_scene_tree_create(&scene->tree);
	const float rgba[4] = { 0.0f, 0.5f, 0.8f, 0.25f };
	struct render_preview prev_a, prev_b;
	struct destroy_spy spy_a = {0}, spy_b = {0};

	/* Explicit finish */
	CHECK(render_preview_init(&prev_a, tree_a, rgba), "init prev_a");
	spy_a.listener.notify = spy_notify;
	wl_signal_add(&prev_a.overlay.node->buffer->events.destroy, &spy_a.listener);
	CHECK(render_preview_show(&prev_a, 0, 0, 100, 100), "show prev_a");
	render_preview_finish(&prev_a);
	CHECK(!render_preview_visible(&prev_a) && prev_a.overlay.node == NULL,
			"prev_a cleared after finish");
	CHECK(spy_a.count == 1, "prev_a 1x1 buffer destroyed once");
	render_preview_finish(&prev_a); /* idempotent */
	render_preview_hide(&prev_a);   /* safe after finish */
	CHECK(!render_preview_show(&prev_a, 0, 0, 100, 100), "show fails after finish");

	/* Parent tree destroyed before finish */
	CHECK(render_preview_init(&prev_b, tree_b, rgba), "init prev_b");
	spy_b.listener.notify = spy_notify;
	wl_signal_add(&prev_b.overlay.node->buffer->events.destroy, &spy_b.listener);
	CHECK(render_preview_show(&prev_b, 10, 10, 200, 200), "show prev_b");
	wlr_scene_node_destroy(&tree_b->node);
	CHECK(!render_preview_visible(&prev_b) && prev_b.overlay.node == NULL,
			"prev_b cleared automatically on parent destroy");
	CHECK(spy_b.count == 1, "prev_b 1x1 buffer destroyed on parent teardown");
	render_preview_hide(&prev_b);
	CHECK(!render_preview_show(&prev_b, 10, 10, 200, 200),
			"show fails safely after parent teardown");
	render_preview_finish(&prev_b);

	wlr_scene_node_destroy(&scene->tree.node);
}

/* 4. Safe failure on NULL, invalid colors, non-positive sizes, and coord overflow. */
static void
test_safe_failure(void)
{
	struct wlr_scene *scene = wlr_scene_create();
	struct wlr_scene_tree *parent = wlr_scene_tree_create(&scene->tree);
	struct render_preview preview;
	const float ok[4] = { 0.1f, 0.4f, 0.7f, 0.3f };
	const float bad_nan[4] = { 0.1f, 0.4f, 0.7f, NAN };
	const float bad_hi[4] = { 1.5f, 0.0f, 0.0f, 0.3f };

	CHECK(!render_preview_init(NULL, parent, ok), "reject NULL preview");
	CHECK(!render_preview_init(&preview, NULL, ok), "reject NULL parent");
	CHECK(!render_preview_init(&preview, parent, NULL), "reject NULL rgba");
	CHECK(!render_preview_init(&preview, parent, bad_nan), "reject NaN rgba");
	CHECK(!render_preview_init(&preview, parent, bad_hi), "reject out-of-range rgba");
	/* Failed init must leave struct safe for hide/show/finish */
	CHECK(!render_preview_visible(&preview), "failed init not visible");
	CHECK(!render_preview_show(&preview, 0, 0, 100, 100), "show fails after failed init");
	render_preview_hide(&preview);
	render_preview_finish(&preview);

	/* Valid init followed by invalid show calls leaves current state intact */
	CHECK(render_preview_init(&preview, parent, ok), "valid init");
	CHECK(render_preview_show(&preview, 20, 30, 200, 150), "valid show");
	CHECK(!render_preview_show(&preview, 0, 0, 0, 100), "reject zero width");
	CHECK(!render_preview_show(&preview, 0, 0, 100, 0), "reject zero height");
	CHECK(!render_preview_show(&preview, 0, 0, -50, 100), "reject negative width");
	CHECK(!render_preview_show(&preview, 0, 0, 100, -50), "reject negative height");
	CHECK(render_preview_visible(&preview)
			&& preview.overlay.node->node.x == 20
			&& preview.overlay.node->node.y == 30
			&& preview.overlay.width == 200
			&& preview.overlay.height == 150,
			"rejected show calls leave visible preview intact");

	/* Relative coordinate overflow check against offset parent */
	wlr_scene_node_set_position(&parent->node, 100, 0);
	CHECK(!render_preview_show(&preview, INT_MIN, 0, 100, 100),
			"reject int overflow when subtracting parent origin");

	CHECK(!render_preview_show(NULL, 0, 0, 100, 100), "reject NULL show");
	CHECK(!render_preview_visible(NULL), "visible(NULL) == false");
	render_preview_hide(NULL);
	render_preview_finish(NULL);

	render_preview_finish(&preview);
	wlr_scene_node_destroy(&scene->tree.node);
}

int
main(void)
{
	test_picking_movement_and_hiding();
	test_offset_parent_absolute_coords();
	test_cleanup_and_parent_destroy();
	test_safe_failure();

	printf("tests/preview/test_preview: %d checks, %d failures\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
