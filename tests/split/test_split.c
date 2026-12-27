/*
 * Standalone strict C tests for src/layouts/split.{h,c} (A1d).
 * See LICENSE file for copyright and license details.
 */
#include "split.h"

#include <float.h>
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
		float initial;
		double start_x;
		double current_x;
		int width;
		int centered;
		int left_edge;
		float expect;
	} cases[] = {
		/* Ordinary master: single signed delta, left_edge ignored */
		{ "ord_zero_drag", 0.55f, 500.0, 500.0, 1000, 0, 0, 0.55f },
		{ "ord_right_grow", 0.50f, 500.0, 600.0, 1000, 0, 0, 0.60f },
		{ "ord_left_shrink", 0.50f, 500.0, 350.0, 1000, 0, 0, 0.35f },
		{ "ord_ignores_left_edge", 0.50f, 500.0, 600.0, 1000, 0, 1, 0.60f },
		{ "ord_subpixel", 0.50f, 100.25, 200.75, 1000, 0, 0, 0.6005f },
		{ "ord_negative_coords", 0.50f, -500.0, -400.0, 1000, 0, 0, 0.60f },

		/* Centered master: double signed delta, reversed for left edge */
		{ "cen_right_grow", 0.50f, 750.0, 800.0, 1000, 1, 0, 0.60f },
		{ "cen_right_shrink", 0.50f, 750.0, 700.0, 1000, 1, 0, 0.40f },
		{ "cen_left_grow", 0.50f, 250.0, 200.0, 1000, 1, 1, 0.60f },
		{ "cen_left_shrink", 0.50f, 250.0, 300.0, 1000, 1, 1, 0.40f },
		{ "cen_nonzero_flags", 0.50f, 250.0, 200.0, 1000, 2, 3, 0.60f },

		/* Clamping to [0.1f, 0.9f] */
		{ "clamp_high_ord", 0.80f, 0.0, 500.0, 1000, 0, 0, SPLIT_RATIO_MAX },
		{ "clamp_low_ord", 0.20f, 500.0, 0.0, 1000, 0, 0, SPLIT_RATIO_MIN },
		{ "clamp_high_cen_r", 0.70f, 0.0, 200.0, 1000, 1, 0, SPLIT_RATIO_MAX },
		{ "clamp_low_cen_r", 0.30f, 200.0, 0.0, 1000, 1, 0, SPLIT_RATIO_MIN },
		{ "clamp_high_cen_l", 0.70f, 200.0, 0.0, 1000, 1, 1, SPLIT_RATIO_MAX },
		{ "clamp_low_cen_l", 0.30f, 0.0, 200.0, 1000, 1, 1, SPLIT_RATIO_MIN },
		{ "clamp_exact_max", 0.50f, 0.0, 400.0, 1000, 0, 0, SPLIT_RATIO_MAX },
		{ "clamp_exact_min", 0.50f, 400.0, 0.0, 1000, 0, 0, SPLIT_RATIO_MIN },
		{ "clamp_low_initial", 0.02f, 100.0, 100.0, 1000, 0, 0, SPLIT_RATIO_MIN },
		{ "clamp_high_initial", 1.50f, 100.0, 100.0, 1000, 0, 0, SPLIT_RATIO_MAX },

		/* Invalid inputs rejected safely */
		{ "width_zero", 0.55f, 100.0, 300.0, 0, 0, 0, 0.55f },
		{ "width_neg", 0.55f, 100.0, 300.0, -500, 1, 1, 0.55f },
		{ "width_int_min", 0.55f, 100.0, 300.0, INT_MIN, 1, 0, 0.55f },
		{ "width_zero_clamps_init", 0.01f, 0.0, 50.0, 0, 0, 0, SPLIT_RATIO_MIN },
		{ "start_nan", 0.55f, (double)NAN, 100.0, 1000, 0, 0, 0.55f },
		{ "curr_nan", 0.55f, 100.0, (double)NAN, 1000, 1, 0, 0.55f },
		{ "start_inf", 0.55f, (double)INFINITY, 100.0, 1000, 0, 0, 0.55f },
		{ "curr_ninf", 0.55f, 100.0, -(double)INFINITY, 1000, 1, 1, 0.55f },
		{ "init_nan", NAN, 0.0, 200.0, 1000, 0, 0, SPLIT_RATIO_DEFAULT },
		{ "init_inf", INFINITY, 0.0, 200.0, 1000, 1, 0, SPLIT_RATIO_DEFAULT },
		{ "init_ninf", -INFINITY, 0.0, 200.0, 1000, 1, 1, SPLIT_RATIO_DEFAULT },

		/* Extreme finite coordinates and widths */
		{ "width_1_grow", 0.50f, 0.0, 1.0, 1, 0, 0, SPLIT_RATIO_MAX },
		{ "width_1_shrink", 0.50f, 1.0, 0.0, 1, 0, 0, SPLIT_RATIO_MIN },
		{ "width_int_max", 0.50f, 0.0, 1000.0, INT_MAX, 0, 0, 0.50f },
		{ "huge_pos_dx", 0.50f, -DBL_MAX, DBL_MAX, 1, 1, 0, SPLIT_RATIO_MAX },
		{ "huge_pos_dx_left", 0.50f, -DBL_MAX, DBL_MAX, 1, 1, 1, SPLIT_RATIO_MIN },
		{ "huge_neg_dx_left", 0.50f, DBL_MAX, -DBL_MAX, 1, 1, 1, SPLIT_RATIO_MAX },
	};
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		float got = split_ratio(cases[i].initial, cases[i].start_x,
				cases[i].current_x, cases[i].width,
				cases[i].centered, cases[i].left_edge);
		CHECK(got >= SPLIT_RATIO_MIN && got <= SPLIT_RATIO_MAX,
				"%s: out of bounds %f", cases[i].name, (double)got);
		CHECK(near_f(got, cases[i].expect),
				"%s: got %.7f want %.7f",
				cases[i].name, (double)got, (double)cases[i].expect);
	}

	/* Exact centered symmetry: outward drag on right edge == outward drag on left edge */
	{
		float r = split_ratio(0.45f, 700.0, 763.5, 1280, 1, 0);
		float l = split_ratio(0.45f, 300.0, 236.5, 1280, 1, 1);
		CHECK(near_f(r, l), "centered symmetry: right=%.7f left=%.7f",
				(double)r, (double)l);
	}

	printf("split tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
