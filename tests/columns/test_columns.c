/*
 * Standalone strict C tests for src/layouts/columns.{h,c} (A1c).
 * See LICENSE file for copyright and license details.
 */
#include "columns.h"
#include "master.h"

#include <limits.h>
#include <math.h>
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

static void
check_plan_invariants(const DwlColumnsPlan *p, int width, int total,
		const char *label)
{
	int hist[DWL_COLUMNS_MAX] = {0};
	int c;
	int i;

	CHECK(p->count >= 1 && p->count <= DWL_COLUMNS_MAX,
			"%s: invalid column count %d", label, p->count);
	if (p->count < 1 || p->count > DWL_COLUMNS_MAX)
		return;
	CHECK(p->total == total && p->gap >= 0,
			"%s: total=%d gap=%d", label, p->total, p->gap);
	CHECK(p->cols[0].x == 0, "%s: cols[0].x=%d", label, p->cols[0].x);
	for (c = 0; c < p->count; c++) {
		CHECK(p->cols[c].width >= 0 && p->cols[c].count > 0,
				"%s: col %d w=%d cnt=%d", label, c,
				p->cols[c].width, p->cols[c].count);
		if (c > 0) {
			CHECK(p->cols[c].x == p->cols[c - 1].x + p->cols[c - 1].width + p->gap,
					"%s: col %d x=%d not contiguous", label, c, p->cols[c].x);
		}
	}
	CHECK(p->cols[p->count - 1].x + p->cols[p->count - 1].width == width,
			"%s: right edge %d != width %d", label,
			p->cols[p->count - 1].x + p->cols[p->count - 1].width, width);

	for (i = 0; i < total; i++) {
		int col = dwl_columns_for_index(p, i);
		CHECK(col >= 0 && col < p->count,
				"%s: index %d mapped to bad col %d", label, i, col);
		if (col >= 0 && col < p->count)
			hist[col]++;
	}
	for (c = 0; c < p->count; c++) {
		CHECK(hist[c] == p->cols[c].count,
				"%s: col %d hist=%d != count=%d", label, c,
				hist[c], p->cols[c].count);
	}
	CHECK(dwl_columns_for_index(p, -1) == -1
			&& dwl_columns_for_index(p, total) == -1,
			"%s: out-of-range index rejected", label);
}

static void
test_invalid_inputs(void)
{
	DwlColumnsPlan p;

	g_groups++;
	CHECK(!dwl_columns_plan(NULL, 800, 2, 1, 0.5f, 0, 3, false), "NULL plan");
	CHECK(!dwl_columns_plan(&p, 0, 2, 1, 0.5f, 0, 3, false) && p.count == 0, "width 0");
	CHECK(!dwl_columns_plan(&p, -100, 2, 1, 0.5f, 0, 3, false), "neg width");
	CHECK(!dwl_columns_plan(&p, 800, 0, 1, 0.5f, 0, 3, false), "count 0");
	CHECK(!dwl_columns_plan(&p, 800, -1, 1, 0.5f, 0, 3, false), "neg count");
	CHECK(!dwl_columns_plan(&p, 800, 2, 1, 0.5f, 0, -1, false), "neg min_width");
	CHECK(!dwl_columns_plan(&p, 800, 2, 1, NAN, 0, 3, false), "NaN mfact");
	CHECK(!dwl_columns_plan(&p, 800, 2, 1, -0.1f, 0, 3, false), "neg mfact");
	CHECK(!dwl_columns_plan(&p, 800, 2, 1, 1.1f, 0, 3, false), ">1 mfact");
	CHECK(dwl_columns_for_index(NULL, 0) == -1, "NULL for_index");
	CHECK(dwl_columns_for_index(&p, 0) == -1, "invalid plan for_index");
}

static void
test_ordinary_master_and_rounding(void)
{
	DwlColumnsPlan p;

	g_groups++;

	/* Zero and negative masters -> 1 column */
	CHECK(dwl_columns_plan(&p, 800, 3, 0, 0.55f, 10, 3, false), "0 masters");
	CHECK(p.count == 1 && !p.centered && p.gap == 0 && p.cols[0].width == 800,
			"0 masters single col");
	check_plan_invariants(&p, 800, 3, "ord 0 masters");

	CHECK(dwl_columns_plan(&p, 800, 2, -2, 0.55f, 10, 3, false), "neg masters");
	CHECK(p.count == 1 && p.masters == 0, "neg masters clamped to 0");
	check_plan_invariants(&p, 800, 2, "ord neg masters");

	/* All masters -> 1 column */
	CHECK(dwl_columns_plan(&p, 800, 2, 3, 0.55f, 10, 3, false), "excess masters");
	CHECK(p.count == 1 && p.masters == 2 && p.gap == 0, "all masters single col");
	check_plan_invariants(&p, 800, 2, "ord all masters");

	/* Preserve exact master_width() rounding on odd widths */
	CHECK(dwl_columns_plan(&p, 101, 2, 1, 0.5f, 0, 3, false), "101 @ 0.5");
	CHECK(p.count == 2 && p.cols[0].width == master_width(101, 2, 1, 0.5f)
			&& p.cols[0].width == 51 && p.cols[1].x == 51 && p.cols[1].width == 50,
			"101 @ 0.5 preserves roundf=51");
	check_plan_invariants(&p, 101, 2, "ord 101 0.5");

	CHECK(dwl_columns_plan(&p, 101, 2, 1, 0.4f, 0, 3, false), "101 @ 0.4");
	CHECK(p.count == 2 && p.cols[0].width == master_width(101, 2, 1, 0.4f)
			&& p.cols[0].width == 40 && p.cols[1].width == 61,
			"101 @ 0.4 preserves roundf=40");
	check_plan_invariants(&p, 101, 2, "ord 101 0.4");

	/* Two columns with inner gap */
	CHECK(dwl_columns_plan(&p, 810, 4, 2, 0.55f, 10, 3, false), "810 gap 10");
	CHECK(p.count == 2 && p.gap == 10 && p.cols[0].width == 440
			&& p.cols[1].x == 450 && p.cols[1].width == 360
			&& p.cols[0].count == 2 && p.cols[1].count == 2,
			"810 with gap 10 matches master_width(800, 0.55)=440");
	CHECK(dwl_columns_for_index(&p, 0) == 0 && dwl_columns_for_index(&p, 1) == 0
			&& dwl_columns_for_index(&p, 2) == 1 && dwl_columns_for_index(&p, 3) == 1,
			"ordinary index mapping");
	check_plan_invariants(&p, 810, 4, "ord gap 10");
}

static void
test_centered_master(void)
{
	DwlColumnsPlan p;

	g_groups++;

	/* Zero masters -> 1 column even when centered */
	CHECK(dwl_columns_plan(&p, 1000, 4, 0, 0.5f, 10, 3, true), "centered 0 masters");
	CHECK(p.count == 1 && !p.centered && p.cols[0].width == 1000,
			"centered 0 masters -> 1 col");
	check_plan_invariants(&p, 1000, 4, "centered 0 masters");

	/* All masters -> 1 column even when centered */
	CHECK(dwl_columns_plan(&p, 1000, 2, 2, 0.5f, 10, 3, true), "centered all masters");
	CHECK(p.count == 1 && !p.centered, "centered all masters -> 1 col");
	check_plan_invariants(&p, 1000, 2, "centered all masters");

	/* Single slave falls back to normal 2 columns */
	CHECK(dwl_columns_plan(&p, 810, 2, 1, 0.55f, 10, 3, true), "centered 1+1");
	CHECK(p.count == 2 && !p.centered && p.gap == 10
			&& p.cols[0].x == 0 && p.cols[0].width == 440 && p.cols[0].count == 1
			&& p.cols[1].x == 450 && p.cols[1].width == 360 && p.cols[1].count == 1,
			"1 slave falls back to normal 2 columns");
	CHECK(dwl_columns_for_index(&p, 0) == 0 && dwl_columns_for_index(&p, 1) == 1,
			"1-slave fallback index mapping");
	check_plan_invariants(&p, 810, 2, "centered 1+1");

	/* 2 masters + 1 slave also falls back to 2 columns */
	CHECK(dwl_columns_plan(&p, 810, 3, 2, 0.55f, 10, 3, true), "centered 2+1");
	CHECK(p.count == 2 && !p.centered && p.cols[0].count == 2 && p.cols[1].count == 1,
			"2 masters + 1 slave falls back to 2 columns");
	check_plan_invariants(&p, 810, 3, "centered 2+1");

	/* 1 master + 2 slaves -> 3 columns, center=1, right=2, left=0 */
	CHECK(dwl_columns_plan(&p, 1000, 3, 1, 0.55f, 10, 3, true), "centered 1+2");
	/* avail = 1000 - 20 = 980; mw = roundf(980*0.55)=539; side=441 -> lw=220, rw=221 */
	CHECK(p.count == 3 && p.centered && p.gap == 10
			&& p.cols[0].x == 0 && p.cols[0].width == 220 && p.cols[0].count == 1
			&& p.cols[1].x == 230 && p.cols[1].width == 539 && p.cols[1].count == 1
			&& p.cols[2].x == 779 && p.cols[2].width == 221 && p.cols[2].count == 1,
			"centered 1+2 geometry matches master_width(980, 0.55)=539");
	CHECK(dwl_columns_for_index(&p, 0) == 1
			&& dwl_columns_for_index(&p, 1) == 2
			&& dwl_columns_for_index(&p, 2) == 0,
			"centered 1+2 order: master->center, s0->right, s1->left");
	check_plan_invariants(&p, 1000, 3, "centered 1+2");

	/* 2 masters + 3 slaves -> alternating right, left, right */
	CHECK(dwl_columns_plan(&p, 1020, 5, 2, 0.5f, 10, 3, true), "centered 2+3");
	/* avail = 1000, mw = 500, side = 500 -> lw=250, rw=250 */
	CHECK(p.count == 3 && p.centered && p.gap == 10
			&& p.cols[0].width == 250 && p.cols[0].count == 1
			&& p.cols[1].width == 500 && p.cols[1].count == 2
			&& p.cols[2].width == 250 && p.cols[2].count == 2,
			"centered 2+3 widths and counts");
	CHECK(dwl_columns_for_index(&p, 0) == 1
			&& dwl_columns_for_index(&p, 1) == 1
			&& dwl_columns_for_index(&p, 2) == 2
			&& dwl_columns_for_index(&p, 3) == 0
			&& dwl_columns_for_index(&p, 4) == 2,
			"centered 2+3 alternation: M,M,R,L,R");
	check_plan_invariants(&p, 1020, 5, "centered 2+3");
}

static void
test_tiny_widths_gaps_and_extremes(void)
{
	DwlColumnsPlan p;
	int w;

	g_groups++;

	/* Tight gap shrinks before sacrificing minimum column widths */
	CHECK(dwl_columns_plan(&p, 25, 3, 1, 0.5f, 10, 5, true), "tight 3-col gap");
	/* spare = 25 - 15 = 10; 10 / 2 = 5 -> xgap = 5, avail = 15, each >= 5 */
	CHECK(p.count == 3 && p.gap == 5
			&& p.cols[0].width >= 5 && p.cols[1].width >= 5 && p.cols[2].width >= 5,
			"3-col shrinks gap to 5 and preserves min_width 5");
	check_plan_invariants(&p, 25, 3, "tight 3-col gap");

	/* Extreme mfact clamped to min_width when space permits */
	CHECK(dwl_columns_plan(&p, 100, 3, 1, 0.99f, 0, 10, true), "high mfact 3-col");
	CHECK(p.cols[1].width == 80 && p.cols[0].width == 10 && p.cols[2].width == 10,
			"high mfact reserves 2*min_width for side columns");
	check_plan_invariants(&p, 100, 3, "high mfact 3-col");

	CHECK(dwl_columns_plan(&p, 100, 3, 1, 0.01f, 0, 10, true), "low mfact 3-col");
	CHECK(p.cols[1].width == 10 && p.cols[0].width == 45 && p.cols[2].width == 45,
			"low mfact reserves min_width for center column");
	check_plan_invariants(&p, 100, 3, "low mfact 3-col");

	/* Tiny widths 1..12 with min_width=5, gap=10 (2-col and 3-col) */
	for (w = 1; w <= 12; w++) {
		CHECK(dwl_columns_plan(&p, w, 2, 1, 0.5f, 10, 5, false), "tiny 2-col w=%d", w);
		check_plan_invariants(&p, w, 2, "tiny 2-col");
		if (w >= 2)
			CHECK(p.cols[0].width >= 1 && p.cols[1].width >= 1,
					"tiny 2-col w=%d keeps >=1px each", w);

		CHECK(dwl_columns_plan(&p, w, 3, 1, 0.5f, 10, 5, true), "tiny 3-col w=%d", w);
		check_plan_invariants(&p, w, 3, "tiny 3-col");
		if (w >= 3)
			CHECK(p.cols[0].width >= 1 && p.cols[1].width >= 1 && p.cols[2].width >= 1,
					"tiny 3-col w=%d keeps >=1px each", w);
	}

	/* Extreme INT_MAX / INT_MIN stress (UBSan check) */
	CHECK(dwl_columns_plan(&p, INT_MAX, 3, 1, 1.0f, 10, 10, true), "INT_MAX mfact 1.0");
	check_plan_invariants(&p, INT_MAX, 3, "INT_MAX mfact 1.0");

	CHECK(dwl_columns_plan(&p, INT_MAX, 3, 1, 0.55f, INT_MAX, INT_MAX, true),
			"INT_MAX width/gap/min");
	CHECK(p.gap == 0, "INT_MAX min_width drops gap safely");
	check_plan_invariants(&p, INT_MAX, 3, "INT_MAX all");

	CHECK(dwl_columns_plan(&p, 800, 3, 1, 0.5f, INT_MIN, 3, true), "INT_MIN gap");
	CHECK(p.gap == 0, "negative gap treated as 0");
	check_plan_invariants(&p, 800, 3, "INT_MIN gap");
}

int
main(void)
{
	test_invalid_inputs();
	test_ordinary_master_and_rounding();
	test_centered_master();
	test_tiny_widths_gaps_and_extremes();

	printf("columns tests: %d groups, %d checks, %d failures\n",
			g_groups, g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
