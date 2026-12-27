/*
 * Standalone strict C tests for src/layouts/floating.{h,c} (C1c).
 * See LICENSE file for copyright and license details.
 */
#include "floating.h"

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

static bool
box_eq(DwlFloatBox a, DwlFloatBox b)
{
	return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static void
test_invalid_inputs(void)
{
	DwlFloatBox ok = { 10, 20, 300, 200 };
	DwlFloatBox area = { 0, 0, 1920, 1080 };
	DwlFloatBox sentinel = { -7, -8, 9, 10 };
	DwlFloatBox out = sentinel;

	g_groups++;
	CHECK(!dwl_float_move(ok, 5, 5, area, NULL), "move NULL out");
	CHECK(!dwl_float_resize(ok, 5, 5, area, 10, 10, NULL), "resize NULL out");
	CHECK(!dwl_float_center(ok, area, 10, 10, NULL), "center NULL out");

	CHECK(!dwl_float_move((DwlFloatBox){ 0, 0, 0, 100 }, 1, 1, area, &out)
			&& box_eq(out, sentinel), "move zero width preserves out");
	CHECK(!dwl_float_move((DwlFloatBox){ 0, 0, 100, -5 }, 1, 1, area, &out)
			&& box_eq(out, sentinel), "move negative height preserves out");
	CHECK(!dwl_float_move(ok, 1, 1, (DwlFloatBox){ 0, 0, 0, 1080 }, &out)
			&& box_eq(out, sentinel), "move zero bounds width");
	CHECK(!dwl_float_move(ok, 1, 1, (DwlFloatBox){ 0, 0, 1920, -1 }, &out)
			&& box_eq(out, sentinel), "move negative bounds height");

	CHECK(!dwl_float_resize(ok, 10, 10, area, -1, 10, &out)
			&& box_eq(out, sentinel), "resize negative min_width");
	CHECK(!dwl_float_resize(ok, 10, 10, area, 10, -1, &out)
			&& box_eq(out, sentinel), "resize negative min_height");
	CHECK(!dwl_float_resize((DwlFloatBox){ 0, 0, -10, 50 }, 10, 10, area, 1, 1, &out)
			&& box_eq(out, sentinel), "resize negative geom width");

	CHECK(!dwl_float_center(ok, area, -1, 0, &out)
			&& box_eq(out, sentinel), "center negative min_width");
	CHECK(!dwl_float_center(ok, (DwlFloatBox){ 0, 0, 100, 0 }, 0, 0, &out)
			&& box_eq(out, sentinel), "center zero bounds height");
}

static void
test_move_clamping_and_oversized(void)
{
	DwlFloatBox area = { 100, 50, 1000, 800 };
	DwlFloatBox out;

	g_groups++;

	/* Basic interior move */
	CHECK(dwl_float_move((DwlFloatBox){ 200, 150, 300, 200 }, 40, -30, area, &out)
			&& box_eq(out, (DwlFloatBox){ 240, 120, 300, 200 }),
			"interior move");

	/* Clamp against all four edges */
	CHECK(dwl_float_move((DwlFloatBox){ 120, 60, 300, 200 }, -500, -500, area, &out)
			&& box_eq(out, (DwlFloatBox){ 100, 50, 300, 200 }),
			"clamp top-left");
	CHECK(dwl_float_move((DwlFloatBox){ 700, 600, 300, 200 }, 500, 500, area, &out)
			&& box_eq(out, (DwlFloatBox){ 800, 650, 300, 200 }),
			"clamp bottom-right");

	/* Zero delta clamps an off-screen window back into bounds */
	CHECK(dwl_float_move((DwlFloatBox){ -200, 2000, 300, 200 }, 0, 0, area, &out)
			&& box_eq(out, (DwlFloatBox){ 100, 650, 300, 200 }),
			"zero-delta move clamps off-screen box");

	/* Exact-fit window stays pinned to area origin */
	CHECK(dwl_float_move((DwlFloatBox){ 100, 50, 1000, 800 }, 50, -50, area, &out)
			&& box_eq(out, (DwlFloatBox){ 100, 50, 1000, 800 }),
			"exact-fit window stays pinned");

	/* Oversized window pans within [area_end - size, area_origin] */
	{
		DwlFloatBox big = { 100, 50, 1400, 1000 }; /* x in [-300, 100], y in [-150, 50] */
		CHECK(dwl_float_move(big, -100, -50, area, &out)
				&& box_eq(out, (DwlFloatBox){ 0, 0, 1400, 1000 }),
				"oversized pan inward");
		CHECK(dwl_float_move(big, -900, -900, area, &out)
				&& box_eq(out, (DwlFloatBox){ -300, -150, 1400, 1000 }),
				"oversized stop at far edge");
		CHECK(dwl_float_move(big, 200, 200, area, &out)
				&& box_eq(out, (DwlFloatBox){ 100, 50, 1400, 1000 }),
				"oversized stop at origin edge");
	}

	/* Negative multi-output coordinates */
	{
		DwlFloatBox neg_area = { -1920, -1080, 1920, 1080 };
		CHECK(dwl_float_move((DwlFloatBox){ -1000, -500, 400, 300 }, 2000, 2000, neg_area, &out)
				&& box_eq(out, (DwlFloatBox){ -400, -300, 400, 300 }),
				"negative monitor clamp bottom-right");
		CHECK(dwl_float_move((DwlFloatBox){ -1800, -900, 400, 300 }, -500, -500, neg_area, &out)
				&& box_eq(out, (DwlFloatBox){ -1920, -1080, 400, 300 }),
				"negative monitor clamp top-left");
	}
}

static void
test_resize_min_max_and_pullin(void)
{
	DwlFloatBox area = { 0, 0, 1280, 720 };
	DwlFloatBox out;

	g_groups++;

	/* Normal grow and shrink */
	CHECK(dwl_float_resize((DwlFloatBox){ 100, 100, 400, 300 }, 80, -50, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 100, 100, 480, 250 }),
			"normal resize");

	/* Clamp down to explicit minimum */
	CHECK(dwl_float_resize((DwlFloatBox){ 100, 100, 200, 200 }, -500, -500, area, 80, 60, &out)
			&& box_eq(out, (DwlFloatBox){ 100, 100, 80, 60 }),
			"clamp to explicit minimum");

	/* min=0 enforces 1px floor */
	CHECK(dwl_float_resize((DwlFloatBox){ 10, 10, 50, 50 }, -100, -100, area, 0, 0, &out)
			&& box_eq(out, (DwlFloatBox){ 10, 10, 1, 1 }),
			"min 0 enforces 1x1 floor");

	/* Clamp up to bounds size and pull x/y inward */
	CHECK(dwl_float_resize((DwlFloatBox){ 900, 500, 300, 200 }, 200, 100, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 780, 420, 500, 300 }),
			"grow near edge pulls origin inward");
	CHECK(dwl_float_resize((DwlFloatBox){ 400, 300, 500, 400 }, 2000, 2000, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 0, 0, 1280, 720 }),
			"grow past bounds caps to usable area");

	/* Oversized window shrinks into bounds on resize */
	CHECK(dwl_float_resize((DwlFloatBox){ -200, -100, 1800, 1000 }, -100, 0, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 0, 0, 1280, 720 }),
			"oversized window clamped to bounds on resize");

	/* Zero-delta resize enforces minimum and bounds */
	CHECK(dwl_float_resize((DwlFloatBox){ 1500, -50, 20, 20 }, 0, 0, area, 80, 60, &out)
			&& box_eq(out, (DwlFloatBox){ 1200, 0, 80, 60 }),
			"zero-delta resize enforces min and pulls inside bounds");

	/* Usable area smaller than requested minimum caps effective minimum to bounds */
	CHECK(dwl_float_resize((DwlFloatBox){ 5, 5, 40, 30 }, -20, 20,
			(DwlFloatBox){ 0, 0, 50, 40 }, 100, 100, &out)
			&& box_eq(out, (DwlFloatBox){ 0, 0, 50, 40 }),
			"min larger than bounds caps to bounds");
}

static void
test_center_normal_and_oversized(void)
{
	DwlFloatBox area = { 20, 30, 1000, 700 };
	DwlFloatBox out;

	g_groups++;

	/* Even and odd centering */
	CHECK(dwl_float_center((DwlFloatBox){ 500, 500, 400, 300 }, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 320, 230, 400, 300 }),
			"even center");
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 301, 201 }, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 369, 279, 301, 201 }),
			"odd center truncates toward origin");

	/* Undersized window raised to minimum before centering */
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 20, 10 }, area, 100, 80, &out)
			&& box_eq(out, (DwlFloatBox){ 470, 340, 100, 80 }),
			"undersized raised to min and centered");

	/* Oversized window clamped to bounds and aligned to area origin */
	CHECK(dwl_float_center((DwlFloatBox){ -500, -500, 1600, 1200 }, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 20, 30, 1000, 700 }),
			"oversized clamped to area");

	/* Mixed: oversized width, normal height */
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 1500, 300 }, area, 64, 64, &out)
			&& box_eq(out, (DwlFloatBox){ 20, 230, 1000, 300 }),
			"mixed oversized width normal height");

	/* Negative monitor coordinates */
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 400, 200 },
			(DwlFloatBox){ -1920, -1080, 1920, 1080 }, 0, 0, &out)
			&& box_eq(out, (DwlFloatBox){ -1160, -640, 400, 200 }),
			"negative monitor center");

	/* Tiny area smaller than min */
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 30, 20 },
			(DwlFloatBox){ 10, 10, 40, 25 }, 100, 100, &out)
			&& box_eq(out, (DwlFloatBox){ 10, 10, 40, 25 }),
			"tiny area caps effective min");
}

static void
test_extreme_signed_arithmetic(void)
{
	DwlFloatBox out;

	g_groups++;

	/* INT_MIN / INT_MAX move without overflow */
	CHECK(dwl_float_move((DwlFloatBox){ INT_MIN, INT_MIN, 100, 100 },
			INT_MIN, INT_MIN, (DwlFloatBox){ INT_MIN, INT_MIN, 1000, 1000 }, &out)
			&& box_eq(out, (DwlFloatBox){ INT_MIN, INT_MIN, 100, 100 }),
			"INT_MIN move saturate");
	CHECK(dwl_float_move((DwlFloatBox){ INT_MAX - 200, INT_MAX - 200, 100, 100 },
			INT_MAX, INT_MAX, (DwlFloatBox){ INT_MAX - 500, INT_MAX - 500, 500, 500 }, &out)
			&& box_eq(out, (DwlFloatBox){ INT_MAX - 100, INT_MAX - 100, 100, 100 }),
			"INT_MAX move clamp");

	/* Oversized INT_MAX window at INT_MIN origin */
	CHECK(dwl_float_move((DwlFloatBox){ INT_MIN, INT_MIN, INT_MAX, INT_MAX },
			-1000, -1000, (DwlFloatBox){ INT_MIN, INT_MIN, 1000, 1000 }, &out)
			&& box_eq(out, (DwlFloatBox){ INT_MIN, INT_MIN, INT_MAX, INT_MAX }),
			"INT_MIN origin with INT_MAX oversized box clamps safely");

	/* Extreme resize deltas */
	CHECK(dwl_float_resize((DwlFloatBox){ 0, 0, 500, 500 },
			INT_MAX, INT_MIN, (DwlFloatBox){ 0, 0, 1920, 1080 }, 50, 50, &out)
			&& box_eq(out, (DwlFloatBox){ 0, 0, 1920, 50 }),
			"extreme resize deltas");
	CHECK(dwl_float_resize((DwlFloatBox){ INT_MIN, INT_MIN, 500, 500 },
			INT_MAX, INT_MAX, (DwlFloatBox){ INT_MIN, INT_MIN, INT_MAX, INT_MAX }, 1, 1, &out)
			&& box_eq(out, (DwlFloatBox){ INT_MIN, INT_MIN, INT_MAX, INT_MAX }),
			"INT_MAX bounds resize");

	/* Extreme center */
	CHECK(dwl_float_center((DwlFloatBox){ 0, 0, 100, 100 },
			(DwlFloatBox){ INT_MIN, INT_MIN, INT_MAX, INT_MAX }, 1, 1, &out)
			&& box_eq(out, (DwlFloatBox){ INT_MIN + (INT_MAX - 100) / 2,
				INT_MIN + (INT_MAX - 100) / 2, 100, 100 }),
			"extreme INT_MIN/INT_MAX center");
}

int
main(void)
{
	test_invalid_inputs();
	test_move_clamping_and_oversized();
	test_resize_min_max_and_pullin();
	test_center_normal_and_oversized();
	test_extreme_signed_arithmetic();

	printf("floating tests: %d groups, %d checks, %d failures\n",
			g_groups, g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
