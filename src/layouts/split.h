/*
 * Pure C horizontal split ratio calculation for pointer drags (A1d).
 * See LICENSE file for copyright and license details.
 *
 * Computes the updated master ratio clamped to [SPLIT_RATIO_MIN, SPLIT_RATIO_MAX]
 * (0.1f..0.9f) from a horizontal pointer drag:
 *   - ordinary master (centered == 0): single signed delta from right divider
 *     (left_edge is ignored).
 *   - centered master (centered != 0): double signed delta from either edge,
 *     reversed when dragging the left edge (left_edge != 0).
 *
 * Rejects invalid inputs safely: non-finite initial falls back to 0.5f;
 * available_width <= 0 or non-finite start_x/current_x preserves clamped initial.
 */
#ifndef DWL_LAYOUTS_SPLIT_H
#define DWL_LAYOUTS_SPLIT_H

#define SPLIT_RATIO_MIN     0.1f
#define SPLIT_RATIO_MAX     0.9f
#define SPLIT_RATIO_DEFAULT 0.5f

float split_ratio(float initial, double start_x, double current_x,
		int available_width, int centered, int left_edge);

#endif /* DWL_LAYOUTS_SPLIT_H */
