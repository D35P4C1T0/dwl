/*
 * Pure C keyboard resize step state helper (A1e).
 * See LICENSE file for copyright and license details.
 *
 * Caller owns mode state, key mapping, and rollback; resize_step() computes
 * the next saturated ratio (.1f.. .9f) and weight (25..400) via split.h and
 * weights.h helpers.
 */
#ifndef DWL_LAYOUTS_RESIZE_H
#define DWL_LAYOUTS_RESIZE_H

#define RESIZE_RATIO_STEP       0.05f
#define RESIZE_RATIO_FINE_STEP  0.01f
#define RESIZE_WEIGHT_STEP      25
#define RESIZE_WEIGHT_FINE_STEP 5

struct resize_state {
	float ratio;
	int weight;
};

struct resize_state resize_step(struct resize_state current,
		int horizontal, int vertical, int fine);

#endif /* DWL_LAYOUTS_RESIZE_H */
