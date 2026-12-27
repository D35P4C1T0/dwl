/*
 * Standalone strict C tests for src/layouts/resize.{h,c} (A1e).
 * See LICENSE file for copyright and license details.
 */
#include "resize.h"
#include "split.h"
#include "weights.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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

static int
near_f(float a, float b)
{
	return isfinite(a) && fabsf(a - b) <= 1e-6f;
}

int
main(void)
{
	const struct {
		const char *name;
		struct resize_state cur;
		int h;
		int v;
		int fine;
		struct resize_state expect;
	} cases[] = {
		/* No-op and single-axis coarse/fine steps */
		{ "noop", { 0.55f, 100 }, 0, 0, 0, { 0.55f, 100 } },
		{ "h_pos_coarse", { 0.50f, 100 }, 1, 0, 0, { 0.55f, 100 } },
		{ "h_neg_coarse", { 0.50f, 100 }, -1, 0, 0, { 0.45f, 100 } },
		{ "h_pos_fine", { 0.50f, 100 }, 1, 0, 1, { 0.51f, 100 } },
		{ "h_neg_fine", { 0.50f, 100 }, -1, 0, 1, { 0.49f, 100 } },
		{ "v_pos_coarse", { 0.50f, 100 }, 0, 1, 0, { 0.50f, 125 } },
		{ "v_neg_coarse", { 0.50f, 100 }, 0, -1, 0, { 0.50f, 75 } },
		{ "v_pos_fine", { 0.50f, 100 }, 0, 1, 1, { 0.50f, 105 } },
		{ "v_neg_fine", { 0.50f, 100 }, 0, -1, 1, { 0.50f, 95 } },
		{ "both_coarse", { 0.50f, 100 }, 1, -1, 0, { 0.55f, 75 } },
		{ "both_fine_truthy", { 0.50f, 100 }, -1, 1, 3, { 0.49f, 105 } },

		/* Sign-only semantics: large magnitudes step once */
		{ "signs_large_pos", { 0.50f, 100 }, INT_MAX, INT_MAX, 0, { 0.55f, 125 } },
		{ "signs_large_neg", { 0.50f, 100 }, INT_MIN, INT_MIN, 0, { 0.45f, 75 } },
		{ "signs_fine_mag", { 0.50f, 100 }, 99, -42, 1, { 0.51f, 95 } },

		/* Ratio and weight saturation */
		{ "sat_ratio_high", { 0.88f, 100 }, 1, 0, 0, { SPLIT_RATIO_MAX, 100 } },
		{ "sat_ratio_low", { 0.12f, 100 }, -1, 0, 0, { SPLIT_RATIO_MIN, 100 } },
		{ "sat_ratio_high_fine", { 0.90f, 100 }, 1, 0, 1, { SPLIT_RATIO_MAX, 100 } },
		{ "sat_ratio_low_fine", { 0.10f, 100 }, -1, 0, 1, { SPLIT_RATIO_MIN, 100 } },
		{ "sat_weight_high", { 0.50f, 390 }, 0, 1, 0, { 0.50f, LAYOUT_WEIGHT_MAX } },
		{ "sat_weight_low", { 0.50f, 30 }, 0, -1, 0, { 0.50f, LAYOUT_WEIGHT_MIN } },
		{ "sat_weight_high_fine", { 0.50f, 398 }, 0, 1, 1, { 0.50f, LAYOUT_WEIGHT_MAX } },
		{ "sat_weight_low_fine", { 0.50f, 27 }, 0, -1, 1, { 0.50f, LAYOUT_WEIGHT_MIN } },

		/* Out-of-range initial values normalized safely via existing helpers */
		{ "init_ratio_low", { 0.01f, 100 }, 0, 0, 0, { SPLIT_RATIO_MIN, 100 } },
		{ "init_ratio_high", { 1.50f, 100 }, 0, 0, 0, { SPLIT_RATIO_MAX, 100 } },
		{ "init_weight_zero", { 0.50f, 0 }, 0, 1, 0, { 0.50f, 125 } },
		{ "init_weight_neg", { 0.50f, INT_MIN }, 0, -1, 1, { 0.50f, 95 } },
		{ "init_weight_over", { 0.50f, INT_MAX }, 0, 0, 0, { 0.50f, LAYOUT_WEIGHT_MAX } },
		{ "init_weight_submin", { 0.50f, 5 }, 0, 0, 0, { 0.50f, LAYOUT_WEIGHT_MIN } },

		/* Non-finite floats handled safely */
		{ "init_nan", { NAN, 100 }, 1, 1, 0, { SPLIT_RATIO_DEFAULT, 125 } },
		{ "init_inf", { INFINITY, 100 }, -1, -1, 1, { SPLIT_RATIO_DEFAULT, 95 } },
		{ "init_ninf", { -INFINITY, 0 }, 0, 0, 0, { SPLIT_RATIO_DEFAULT, LAYOUT_WEIGHT_DEFAULT } },
	};
	size_t i;

	CHECK(RESIZE_WEIGHT_STEP == LAYOUT_WEIGHT_STEP, "weight step matches weights.h");

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct resize_state got = resize_step(cases[i].cur,
				cases[i].h, cases[i].v, cases[i].fine);
		CHECK(isfinite(got.ratio) && got.ratio >= SPLIT_RATIO_MIN
				&& got.ratio <= SPLIT_RATIO_MAX,
				"%s: ratio out of bounds %f", cases[i].name, (double)got.ratio);
		CHECK(got.weight >= LAYOUT_WEIGHT_MIN && got.weight <= LAYOUT_WEIGHT_MAX,
				"%s: weight out of bounds %d", cases[i].name, got.weight);
		CHECK(near_f(got.ratio, cases[i].expect.ratio)
				&& got.weight == cases[i].expect.weight,
				"%s: got (%.6f, %d) want (%.6f, %d)", cases[i].name,
				(double)got.ratio, got.weight,
				(double)cases[i].expect.ratio, cases[i].expect.weight);
	}

	/* Value-state progression and caller rollback */
	{
		struct resize_state saved = { 0.55f, 100 };
		struct resize_state cur = saved;
		cur = resize_step(cur, 1, 1, 0);
		cur = resize_step(cur, 1, -1, 1);
		CHECK(near_f(cur.ratio, 0.61f) && cur.weight == 120,
				"progression: got (%.6f, %d)", (double)cur.ratio, cur.weight);
		cur = saved;
		CHECK(near_f(cur.ratio, 0.55f) && cur.weight == 100,
				"rollback preserves original value state");
	}

	printf("resize tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
