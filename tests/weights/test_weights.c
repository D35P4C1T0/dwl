/*
 * Deterministic unit tests for src/layouts/weights.c (Task B1c).
 */
#include "weights.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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

/* 1. Weight normalization and saturating adjustments. */
static void
test_weight_bounds_and_adjust(void)
{
	CHECK(layout_weight_effective(0) == LAYOUT_WEIGHT_DEFAULT, "0 maps to default 100");
	CHECK(layout_weight_effective(-50) == LAYOUT_WEIGHT_DEFAULT, "negative maps to default");
	CHECK(layout_weight_effective(1) == LAYOUT_WEIGHT_MIN, "below min clamps to 25");
	CHECK(layout_weight_effective(25) == 25, "exact min preserved");
	CHECK(layout_weight_effective(175) == 175, "in-range preserved");
	CHECK(layout_weight_effective(400) == 400, "exact max preserved");
	CHECK(layout_weight_effective(999) == LAYOUT_WEIGHT_MAX, "above max clamps to 400");

	CHECK(layout_weight_adjust(0, LAYOUT_WEIGHT_STEP) == 125, "default + step = 125");
	CHECK(layout_weight_adjust(0, -LAYOUT_WEIGHT_STEP) == 75, "default - step = 75");
	CHECK(layout_weight_adjust(25, -LAYOUT_WEIGHT_STEP) == 25, "saturates at min 25");
	CHECK(layout_weight_adjust(400, LAYOUT_WEIGHT_STEP) == 400, "saturates at max 400");
	CHECK(layout_weight_adjust(100, INT_MAX) == LAYOUT_WEIGHT_MAX, "INT_MAX saturates cleanly");
	CHECK(layout_weight_adjust(100, INT_MIN) == LAYOUT_WEIGHT_MIN, "INT_MIN saturates cleanly");
	CHECK(layout_weight_adjust(390, 25) == 400, "partial step saturates at 400");
	CHECK(layout_weight_adjust(30, -25) == 25, "partial step saturates at 25");
}

/* 2. Exact parity with stock dwl equal-division rounding across heights/gaps/counts. */
static void
test_stock_equal_division_parity(void)
{
	static const int heights[] = { 1, 7, 10, 100, 101, 102, 768, 1080, 1440 };
	static const int gaps[] = { 0, 1, 8, 15 };
	size_t hi, gi;

	for (hi = 0; hi < sizeof(heights) / sizeof(heights[0]); hi++) {
		for (gi = 0; gi < sizeof(gaps) / sizeof(gaps[0]); gi++) {
			int n;
			for (n = 1; n <= 7; n++) {
				int area_h = heights[hi];
				int gap = gaps[gi];
				int used_stock = 0;
				int used_w = 0;
				int i;

				if (area_h < n * 3 + (n - 1) * gap)
					continue;
				for (i = 0; i < n; i++) {
					int rem = n - i;
					int stock_h = (area_h - used_stock - (rem - 1) * gap) / rem;
					int w_h = layout_weight_row_height(area_h - used_w, rem,
							gap, 3, LAYOUT_WEIGHT_DEFAULT,
							(int64_t)rem * LAYOUT_WEIGHT_DEFAULT);
					CHECK(w_h == stock_h, "equal weights match stock dwl rounding");
					used_stock += stock_h + gap;
					used_w += w_h + gap;
				}
				CHECK(used_w - gap == area_h, "equal weights fill exact column height");
			}
		}
	}
}

/* 3. Weighted ratios, minimum reservation, last-row remainder, and cramped degradation. */
static void
test_weighted_ratios_and_minima(void)
{
	/* Clean 2:1 ratio on 900px (no gap, min=3) -> exact 600 + 300 */
	CHECK(layout_weight_row_height(900, 2, 0, 3, 200, 300) == 600, "2:1 first row == 600");
	CHECK(layout_weight_row_height(300, 1, 0, 3, 100, 100) == 300, "2:1 last row == 300");

	/* Extreme 400 vs 25 vs 25 (total 450) on 100px with min_h=20:
	 * raw 88 must clamp to 100 - 2*20 = 60, leaving 20 and 20. */
	{
		int h0 = layout_weight_row_height(100, 3, 0, 20, 400, 450);
		int h1 = layout_weight_row_height(100 - h0, 2, 0, 20, 25, 50);
		int h2 = layout_weight_row_height(100 - h0 - h1, 1, 0, 20, 25, 25);
		CHECK(h0 == 60 && h1 == 20 && h2 == 20,
				"heavy weight reserves min_height for remaining rows");
	}

	/* Extreme 25 vs 400 vs 400 (total 825) on 100px with min_h=20:
	 * raw 3 must clamp up to min_h=20, leaving 40 and 40. */
	{
		int h0 = layout_weight_row_height(100, 3, 0, 20, 25, 825);
		int h1 = layout_weight_row_height(100 - h0, 2, 0, 20, 400, 800);
		int h2 = layout_weight_row_height(100 - h0 - h1, 1, 0, 20, 400, 400);
		CHECK(h0 == 20 && h1 == 40 && h2 == 40,
				"light weight floored to min_height when space allows");
	}

	/* Cramped column (usable < rows * min_h): degrades smoothly without starvation */
	{
		int h0 = layout_weight_row_height(30, 3, 0, 20, 400, 450);
		int h1 = layout_weight_row_height(30 - h0, 2, 0, 20, 25, 50);
		int h2 = layout_weight_row_height(30 - h0 - h1, 1, 0, 20, 25, 25);
		CHECK(h0 == 10 && h1 == 10 && h2 == 10,
				"cramped 30px / 3 rows avoids starving light rows");
		CHECK(h0 + h1 + h2 == 30, "cramped rows sum to exact usable height");
	}
}

/* 4. Constraints feedback loop mirroring dwl tile() -> resize() -> applybounds(). */
static void
test_constraints_feedback_example(void)
{
	/* Case A: Row 0 has a client min-height constraint of 400px (larger than its 220px share).
	 * Remaining rows [200, 100] redistribute the leftover 480px cleanly 2:1 -> 320 + 160. */
	{
		const int weights[3] = { 100, 200, 100 };
		const int client_min[3] = { 400, 0, 0 };
		int got[3];
		int area_h = 900;
		int gap = 10;
		int used = 0;
		int64_t rem_w = 400;
		int i;

		for (i = 0; i < 3; i++) {
			int w = layout_weight_effective(weights[i]);
			int h = layout_weight_row_height(area_h - used, 3 - i, gap, 3, w, rem_w);
			/* Simulate resize() applying client size hints */
			if (h < client_min[i])
				h = client_min[i];
			got[i] = h;
			used += h + gap;
			rem_w -= w;
		}
		CHECK(got[0] == 400 && got[1] == 320 && got[2] == 160,
				"min-height constraint feeds back into remaining weighted rows");
		CHECK(used - gap == area_h, "constrained column still totals exact 900px");
	}

	/* Case B: Row 0 has a client max-height constraint of 150px (smaller than 220px).
	 * Leftover 740px (730px usable after 10px gap) splits 2:1 -> 486 + 244. */
	{
		const int weights[3] = { 100, 200, 100 };
		int got[3];
		int area_h = 900;
		int gap = 10;
		int used = 0;
		int64_t rem_w = 400;
		int i;

		for (i = 0; i < 3; i++) {
			int w = layout_weight_effective(weights[i]);
			int h = layout_weight_row_height(area_h - used, 3 - i, gap, 3, w, rem_w);
			if (i == 0 && h > 150)
				h = 150;
			got[i] = h;
			used += h + gap;
			rem_w -= w;
		}
		CHECK(got[0] == 150 && got[1] == 486 && got[2] == 244,
				"max-height constraint redistributes freed pixels proportionally");
		CHECK(used - gap == area_h, "max-constrained column totals exact 900px");
	}

	/* Case C: Row 0's min-height exceeds entire column -> remaining rows get 0 (no UB/negative). */
	CHECK(layout_weight_row_height(-60, 2, 10, 3, 100, 200) == 0,
			"exhausted column returns 0 cleanly");
	CHECK(layout_weight_row_height(-60, 1, 10, 3, 100, 100) == 0,
			"exhausted last row returns 0 cleanly");
}

/* 5. Extremes and invalid / inconsistent inputs without signed overflow. */
static void
test_extremes_and_invalid_inputs(void)
{
	/* Invalid row counts */
	CHECK(layout_weight_row_height(1000, 0, 10, 3, 100, 100) == 0, "0 rows -> 0");
	CHECK(layout_weight_row_height(1000, -5, 10, 3, 100, 100) == 0, "negative rows -> 0");

	/* Negative gap / negative min_height sanitized to 0 */
	CHECK(layout_weight_row_height(100, 2, -10, -5, 100, 200) == 50,
			"negative gap and min_height treated as 0");

	/* Invalid / inconsistent remaining_weight */
	CHECK(layout_weight_row_height(100, 2, 0, 3, 100, 0) == 50,
			"zero remaining_weight falls back to equal division");
	CHECK(layout_weight_row_height(100, 2, 0, 3, 100, -50) == 50,
			"negative remaining_weight falls back to equal division");
	CHECK(layout_weight_row_height(100, 2, 0, 10, 200, 50) == 90,
			"remaining_weight < current_weight still reserves min_height");

	/* INT_MAX / INT_MIN / INT64_MAX overflow immunity */
	CHECK(layout_weight_row_height(INT_MAX, 2, 0, 3, 400, 800) == INT_MAX / 2,
			"INT_MAX height with max weight does not overflow");
	CHECK(layout_weight_row_height(INT_MAX, 1, 0, 3, 100, 100) == INT_MAX,
			"INT_MAX last row returns INT_MAX");
	CHECK(layout_weight_row_height(INT_MIN, 2, 10, 3, 100, 200) == 0,
			"INT_MIN remaining_height returns 0 without underflow");
	CHECK(layout_weight_row_height(1000, INT_MAX, INT_MAX, INT_MAX, 100, INT64_MAX) == 0,
			"INT_MAX rows/gap/min with INT64_MAX weight avoids overflow");
	CHECK(layout_weight_row_height(1000, 2, 0, INT_MAX, 400, 500) == 500,
			"INT_MAX min_height degrades smoothly to usable/rows without overflow");
	CHECK(layout_weight_row_height(1000, 2, 0, 3, 100, INT64_MAX) == 3,
			"huge remaining_weight still honors min_height floor");
}

int
main(void)
{
	test_weight_bounds_and_adjust();
	test_stock_equal_division_parity();
	test_weighted_ratios_and_minima();
	test_constraints_feedback_example();
	test_extremes_and_invalid_inputs();

	printf("tests/weights/test_weights: %d checks, %d failures\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
