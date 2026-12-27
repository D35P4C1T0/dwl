/*
 * Standalone strict C tests for src/layouts/direction.{h,c} (A1b).
 * See LICENSE file for copyright and license details.
 */
#include "direction.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

static int g_groups = 0;
static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

typedef struct {
	uint64_t id;
	DwlRect rect;
} Item;

static bool
pick_neighbor(DwlDirection dir, Item origin, const Item *items, size_t n,
		bool wrap, uint64_t *out_id)
{
	DwlDirSearch s;
	size_t i;

	if (!dwl_dir_search_init(&s, dir, origin.id, origin.rect, wrap))
		return false;
	for (i = 0; i < n; i++)
		dwl_dir_search_consider(&s, items[i].id, items[i].rect);
	return dwl_dir_search_finish(&s, out_id);
}

static void
test_invalid_inputs(void)
{
	DwlDirSearch s;
	uint64_t out = 999;
	DwlRect ok = { 0, 0, 100, 100 };

	g_groups++;
	CHECK(!dwl_dir_search_init(NULL, DWL_DIR_RIGHT, 1, ok, false), "NULL search");
	CHECK(!dwl_dir_search_init(&s, (DwlDirection)99, 1, ok, false), "bad dir");
	CHECK(!dwl_dir_search_finish(&s, &out) && out == 999, "bad dir finish keeps out");
	CHECK(!dwl_dir_search_init(&s, DWL_DIR_LEFT, 0, ok, false), "origin id 0");
	CHECK(!dwl_dir_search_init(&s, DWL_DIR_UP, 1, (DwlRect){ 0, 0, 0, 100 }, false), "zero width");
	CHECK(!dwl_dir_search_init(&s, DWL_DIR_DOWN, 1, (DwlRect){ 0, 0, 100, -5 }, false), "neg height");

	/* Invalid candidates ignored */
	CHECK(dwl_dir_search_init(&s, DWL_DIR_RIGHT, 1, ok, true), "valid init");
	dwl_dir_search_consider(NULL, 2, (DwlRect){ 200, 0, 100, 100 });
	dwl_dir_search_consider(&s, 0, (DwlRect){ 200, 0, 100, 100 });
	dwl_dir_search_consider(&s, 1, (DwlRect){ 200, 0, 100, 100 });
	dwl_dir_search_consider(&s, 2, (DwlRect){ 200, 0, 0, 100 });
	dwl_dir_search_consider(&s, 3, (DwlRect){ 200, 0, 100, -1 });
	CHECK(!dwl_dir_search_finish(&s, &out) && out == 999, "all invalid candidates ignored");
	CHECK(!dwl_dir_search_finish(NULL, &out), "NULL finish");

	/* NULL out_id supported */
	dwl_dir_search_consider(&s, 4, (DwlRect){ 200, 0, 100, 100 });
	CHECK(dwl_dir_search_finish(&s, NULL), "finish allows NULL out_id");
}

static void
test_four_way_grid_and_wrap(void)
{
	/* 2x2 grid: TL(1), TR(2), BL(3), BR(4) */
	const Item grid[] = {
		{ 1, { 0, 0, 500, 500 } },
		{ 2, { 500, 0, 500, 500 } },
		{ 3, { 0, 500, 500, 500 } },
		{ 4, { 500, 500, 500, 500 } },
	};
	const struct {
		size_t orig;
		DwlDirection dir;
		bool wrap;
		bool expect_found;
		uint64_t expect_id;
	} cases[] = {
		/* Without wrap */
		{ 0, DWL_DIR_RIGHT, false, true, 2 },
		{ 0, DWL_DIR_DOWN, false, true, 3 },
		{ 0, DWL_DIR_LEFT, false, false, 0 },
		{ 0, DWL_DIR_UP, false, false, 0 },
		{ 3, DWL_DIR_LEFT, false, true, 3 },
		{ 3, DWL_DIR_UP, false, true, 2 },
		{ 3, DWL_DIR_RIGHT, false, false, 0 },
		{ 3, DWL_DIR_DOWN, false, false, 0 },
		/* With wrap */
		{ 0, DWL_DIR_LEFT, true, true, 2 },
		{ 0, DWL_DIR_UP, true, true, 3 },
		{ 1, DWL_DIR_RIGHT, true, true, 1 },
		{ 1, DWL_DIR_UP, true, true, 4 },
		{ 2, DWL_DIR_LEFT, true, true, 4 },
		{ 2, DWL_DIR_DOWN, true, true, 1 },
		{ 3, DWL_DIR_RIGHT, true, true, 3 },
		{ 3, DWL_DIR_DOWN, true, true, 2 },
	};
	size_t i;

	g_groups++;
	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		uint64_t got = 0;
		bool found = pick_neighbor(cases[i].dir, grid[cases[i].orig],
				grid, sizeof(grid) / sizeof(grid[0]), cases[i].wrap, &got);
		CHECK(found == cases[i].expect_found
				&& (!found || got == cases[i].expect_id),
				"grid case %zu: found=%d id=%llu want (%d,%llu)",
				i, found, (unsigned long long)got,
				cases[i].expect_found, (unsigned long long)cases[i].expect_id);
	}
}

static void
test_overlap_distance_and_alignment(void)
{
	uint64_t got = 0;

	g_groups++;

	/* 1. Orthogonal overlap beats closer corner-touching diagonal */
	{
		Item orig = { 1, { 0, 0, 400, 400 } };
		Item cands[] = {
			{ 2, { 400, 400, 400, 400 } }, /* corner touch: overlap=0, gap=0 */
			{ 3, { 500, 100, 300, 200 } }, /* direct right: overlap=200, gap=100 */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 3,
				"overlap beats diagonal corner touch");
	}

	/* 2. 1px overlap counts; 0px touch does not */
	{
		Item orig = { 1, { 0, 0, 400, 400 } };
		Item cands[] = {
			{ 2, { 400, 400, 400, 400 } }, /* overlap=0 */
			{ 3, { 600, 399, 400, 400 } }, /* overlap=1 */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 3,
				"1px overlap beats 0px touch");
	}

	/* 3. Near overlapping column beats taller far overlapping column (edge_dist before overlap size) */
	{
		Item orig = { 1, { 0, 0, 500, 1000 } };
		Item cands[] = {
			{ 2, { 750, 0, 250, 1000 } },  /* far full-height column, gap=250 */
			{ 3, { 500, 0, 250, 500 } },   /* near half-height column, gap=0 */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 3,
				"near overlapping column beats taller far column");
	}

	/* 4. Same overlap & edge_dist: better orthogonal center alignment wins (odd-size 0.5px precision) */
	{
		Item orig = { 1, { 0, 100, 400, 101 } }; /* y center*2 = 301 */
		Item cands[] = {
			{ 2, { 410, 101, 400, 100 } }, /* y center*2 = 302 (diff 1) */
			{ 3, { 410, 100, 400, 102 } }, /* y center*2 = 302 (diff 1, larger id) */
			{ 4, { 410, 100, 400, 101 } }, /* y center*2 = 301 (diff 0) */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 3, false, &got) && got == 4,
				"exact doubled-center alignment wins");
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 2,
				"equal 0.5px alignment breaks tie by smaller id");
	}

	/* 5. No overlapping neighbor: fallback among non-overlapping still picks closer edge then alignment */
	{
		Item orig = { 1, { 0, 0, 300, 300 } };
		Item cands[] = {
			{ 2, { 350, 400, 300, 300 } }, /* gap=50 */
			{ 3, { 300, 500, 300, 300 } }, /* gap=0 */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 3,
				"non-overlapping picks smaller edge_dist");
	}

	/* 6. Partially overlapping floating window ahead beats distant tiled window */
	{
		Item orig = { 1, { 0, 0, 400, 400 } };
		Item cands[] = {
			{ 2, { 420, 0, 400, 400 } }, /* gap=20 */
			{ 3, { 300, 0, 400, 400 } }, /* overlaps right half, gap=0, center ahead */
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, cands, 2, false, &got) && got == 3,
				"partially overlapping window ahead beats gapped window");
	}
}

static void
test_ties_and_order_independence(void)
{
	/* Master + symmetric 2-window right stack */
	Item master = { 1, { 0, 0, 500, 1000 } };
	Item order_a[] = {
		{ 20, { 500, 0, 500, 500 } },
		{ 10, { 500, 500, 500, 500 } },
	};
	Item order_b[] = {
		{ 10, { 500, 500, 500, 500 } },
		{ 20, { 500, 0, 500, 500 } },
	};
	uint64_t got_a = 0;
	uint64_t got_b = 0;

	g_groups++;
	/* Forward tie-break */
	CHECK(pick_neighbor(DWL_DIR_RIGHT, master, order_a, 2, false, &got_a) && got_a == 10,
			"forward tie-break picks smaller id (order A)");
	CHECK(pick_neighbor(DWL_DIR_RIGHT, master, order_b, 2, false, &got_b) && got_b == 10,
			"forward tie-break order-independent (order B)");

	/* Wrap tie-break (looking LEFT from master wraps to symmetric right stack) */
	CHECK(pick_neighbor(DWL_DIR_LEFT, master, order_a, 2, true, &got_a) && got_a == 10,
			"wrap tie-break picks smaller id (order A)");
	CHECK(pick_neighbor(DWL_DIR_LEFT, master, order_b, 2, true, &got_b) && got_b == 10,
			"wrap tie-break order-independent (order B)");

	/* Identical rects tie-break */
	{
		Item orig = { 1, { 0, 0, 200, 200 } };
		Item dup_a[] = { { 50, { 200, 0, 200, 200 } }, { 7, { 200, 0, 200, 200 } } };
		Item dup_b[] = { { 7, { 200, 0, 200, 200 } }, { 50, { 200, 0, 200, 200 } } };
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, dup_a, 2, false, &got_a) && got_a == 7,
				"identical rects pick smaller id (A)");
		CHECK(pick_neighbor(DWL_DIR_RIGHT, orig, dup_b, 2, false, &got_b) && got_b == 7,
				"identical rects pick smaller id (B)");
	}
}

static void
test_wrap_edge_cases(void)
{
	uint64_t got = 0;

	g_groups++;

	/* 3-column horizontal strip: C right -> A, A left -> C, B right -> C (forward beats wrap) */
	{
		Item cols[] = {
			{ 1, { 0, 0, 300, 600 } },
			{ 2, { 300, 0, 300, 600 } },
			{ 3, { 600, 0, 300, 600 } },
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, cols[2], cols, 3, true, &got) && got == 1,
				"3-col wrap right from C -> A");
		CHECK(pick_neighbor(DWL_DIR_LEFT, cols[0], cols, 3, true, &got) && got == 3,
				"3-col wrap left from A -> C");
		CHECK(pick_neighbor(DWL_DIR_RIGHT, cols[1], cols, 3, true, &got) && got == 3,
				"forward beats wrap on middle column");
	}

	/* 3-row vertical strip */
	{
		Item rows[] = {
			{ 1, { 0, 0, 600, 200 } },
			{ 2, { 0, 200, 600, 200 } },
			{ 3, { 0, 400, 600, 200 } },
		};
		CHECK(pick_neighbor(DWL_DIR_DOWN, rows[2], rows, 3, true, &got) && got == 1,
				"3-row wrap down -> top");
		CHECK(pick_neighbor(DWL_DIR_UP, rows[0], rows, 3, true, &got) && got == 3,
				"3-row wrap up -> bottom");
		/* Horizontal movement in pure vertical stack must NOT jump vertically even with wrap */
		CHECK(!pick_neighbor(DWL_DIR_RIGHT, rows[0], rows, 3, true, &got),
				"vertical stack does not wrap horizontally right");
		CHECK(!pick_neighbor(DWL_DIR_LEFT, rows[0], rows, 3, true, &got),
				"vertical stack does not wrap horizontally left");
	}
}

static void
test_extreme_coordinates(void)
{
	uint64_t got = 0;

	g_groups++;

	/* Extreme INT_MIN / INT_MAX coordinates with max int widths/heights (UBSan stress) */
	{
		Item left = { 1, { INT_MIN, INT_MIN, INT_MAX, INT_MAX } };
		Item mid = { 2, { 0, 0, 1000, 1000 } };
		Item right = { 3, { INT_MAX, INT_MAX, INT_MAX, INT_MAX } };
		Item all[] = { left, mid, right };

		CHECK(pick_neighbor(DWL_DIR_RIGHT, left, all, 3, false, &got) && got == 2,
				"extreme INT_MIN right -> mid");
		CHECK(pick_neighbor(DWL_DIR_RIGHT, mid, all, 3, false, &got) && got == 3,
				"extreme mid right -> INT_MAX");
		CHECK(pick_neighbor(DWL_DIR_RIGHT, right, all, 3, true, &got) && got == 1,
				"extreme INT_MAX wrap right -> INT_MIN");
		CHECK(pick_neighbor(DWL_DIR_LEFT, left, all, 3, true, &got) && got == 3,
				"extreme INT_MIN wrap left -> INT_MAX");
		CHECK(pick_neighbor(DWL_DIR_DOWN, left, all, 3, false, &got) && got == 2,
				"extreme INT_MIN down -> mid");
		CHECK(pick_neighbor(DWL_DIR_UP, right, all, 3, false, &got) && got == 2,
				"extreme INT_MAX up -> mid");
		CHECK(pick_neighbor(DWL_DIR_UP, left, all, 3, true, &got) && got == 3,
				"extreme INT_MIN wrap up -> INT_MAX");
		CHECK(pick_neighbor(DWL_DIR_DOWN, right, all, 3, true, &got) && got == 1,
				"extreme INT_MAX wrap down -> INT_MIN");
	}

	/* Negative multi-output layout coordinates */
	{
		Item items[] = {
			{ 1, { -1920, -1080, 1920, 1080 } },
			{ 2, { 0, -1080, 1920, 1080 } },
			{ 3, { -1920, 0, 1920, 1080 } },
		};
		CHECK(pick_neighbor(DWL_DIR_RIGHT, items[0], items, 3, false, &got) && got == 2,
				"negative coords right");
		CHECK(pick_neighbor(DWL_DIR_DOWN, items[0], items, 3, false, &got) && got == 3,
				"negative coords down");
		CHECK(pick_neighbor(DWL_DIR_LEFT, items[1], items, 3, false, &got) && got == 1,
				"negative coords left");
		CHECK(pick_neighbor(DWL_DIR_UP, items[2], items, 3, false, &got) && got == 1,
				"negative coords up");
	}
}

int
main(void)
{
	test_invalid_inputs();
	test_four_way_grid_and_wrap();
	test_overlap_distance_and_alignment();
	test_ties_and_order_independence();
	test_wrap_edge_cases();
	test_extreme_coordinates();

	printf("direction tests: %d groups, %d checks, %d failures\n",
			g_groups, g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
