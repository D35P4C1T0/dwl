/*
 * Pure C keyboard resize step state helper (A1e).
 * See LICENSE file for copyright and license details.
 */
#include "resize.h"
#include "split.h"
#include "weights.h"

struct resize_state
resize_step(struct resize_state current, int horizontal, int vertical, int fine)
{
	struct resize_state next;
	int h_sign = (horizontal > 0) - (horizontal < 0);
	int v_sign = (vertical > 0) - (vertical < 0);
	double r_step = fine ? (double)RESIZE_RATIO_FINE_STEP : (double)RESIZE_RATIO_STEP;
	int w_step = fine ? RESIZE_WEIGHT_FINE_STEP : LAYOUT_WEIGHT_STEP;

	next.ratio = split_ratio(current.ratio, 0.0, (double)h_sign * r_step, 1, 0, 0);
	next.weight = layout_weight_adjust(current.weight, v_sign * w_step);
	return next;
}
