/*
 * Pure C horizontal split ratio calculation for pointer drags (A1d).
 * See LICENSE file for copyright and license details.
 */
#include "split.h"

#include <math.h>

static float
clamp_ratio_f(float r)
{
	if (r < SPLIT_RATIO_MIN)
		return SPLIT_RATIO_MIN;
	if (r > SPLIT_RATIO_MAX)
		return SPLIT_RATIO_MAX;
	return r;
}

float
split_ratio(float initial, double start_x, double current_x,
		int available_width, int centered, int left_edge)
{
	float base;
	double dx;
	double scale;
	double next;

	if (!isfinite(initial))
		return SPLIT_RATIO_DEFAULT;
	base = clamp_ratio_f(initial);
	if (available_width <= 0 || !isfinite(start_x) || !isfinite(current_x))
		return base;

	dx = current_x - start_x;
	scale = centered ? (left_edge ? -2.0 : 2.0) : 1.0;
	next = (double)base + (dx / (double)available_width) * scale;

	if (next <= (double)SPLIT_RATIO_MIN)
		return SPLIT_RATIO_MIN;
	if (next >= (double)SPLIT_RATIO_MAX)
		return SPLIT_RATIO_MAX;
	return (float)next;
}
