/*
 * Pure C per-window vertical stack weights and row height calculation (Task B1c).
 */
#include "weights.h"

int
layout_weight_effective(int weight)
{
	if (weight <= 0)
		return LAYOUT_WEIGHT_DEFAULT;
	if (weight < LAYOUT_WEIGHT_MIN)
		return LAYOUT_WEIGHT_MIN;
	if (weight > LAYOUT_WEIGHT_MAX)
		return LAYOUT_WEIGHT_MAX;
	return weight;
}

int
layout_weight_adjust(int weight, int delta)
{
	int64_t next = (int64_t)layout_weight_effective(weight) + (int64_t)delta;

	if (next < LAYOUT_WEIGHT_MIN)
		return LAYOUT_WEIGHT_MIN;
	if (next > LAYOUT_WEIGHT_MAX)
		return LAYOUT_WEIGHT_MAX;
	return (int)next;
}

int
layout_weight_row_height(int remaining_height, int remaining_rows,
		int inner_gap, int min_height, int current_weight,
		int64_t remaining_weight)
{
	int64_t gap;
	int64_t min_h;
	int64_t usable;
	int64_t eff_min;
	int64_t max_h;
	int64_t w;
	int64_t h;

	if (remaining_rows <= 0)
		return 0;

	gap = inner_gap > 0 ? (int64_t)inner_gap : 0;
	min_h = min_height > 0 ? (int64_t)min_height : 0;
	usable = (int64_t)remaining_height - (int64_t)(remaining_rows - 1) * gap;
	if (usable <= 0)
		return 0;

	if (remaining_rows == 1)
		return (int)usable;

	/* Reserve min_height for every remaining row whenever usable >= rows * min_h;
	 * use division to avoid multiplying remaining_rows * min_h. */
	eff_min = min_h <= usable / remaining_rows ? min_h : usable / remaining_rows;
	max_h = usable - (int64_t)(remaining_rows - 1) * eff_min;

	w = layout_weight_effective(current_weight);
	if (remaining_weight <= 0) {
		h = usable / remaining_rows;
	} else {
		int64_t denom = remaining_weight >= w ? remaining_weight : w;
		h = (usable * w) / denom;
	}

	if (h < eff_min)
		h = eff_min;
	if (h > max_h)
		h = max_h;
	return (int)h;
}
