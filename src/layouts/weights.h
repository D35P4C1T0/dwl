/*
 * Pure C per-window vertical stack weights and row height calculation (Task B1c).
 *
 * No wlroots includes, no horizontal geometry, no allocations.
 */
#ifndef DWL_LAYOUTS_WEIGHTS_H
#define DWL_LAYOUTS_WEIGHTS_H

#include <stdint.h>

#define LAYOUT_WEIGHT_DEFAULT 100
#define LAYOUT_WEIGHT_STEP    25
#define LAYOUT_WEIGHT_MIN     25
#define LAYOUT_WEIGHT_MAX     400

/* Normalize a stored weight: <= 0 maps to LAYOUT_WEIGHT_DEFAULT (100),
 * positive values clamp to [LAYOUT_WEIGHT_MIN, LAYOUT_WEIGHT_MAX]. */
int layout_weight_effective(int weight);

/* Saturating weight adjustment by `delta` within [25, 400] (overflow-safe). */
int layout_weight_adjust(int weight, int delta);

/* Compute the next row's height inside a vertical column:
 * - remaining_height: height left in the column INCLUDING gaps between remaining rows
 * - remaining_rows:   rows left to place (including this row); <= 0 returns 0
 * - inner_gap:        vertical gap between adjacent rows (negative treated as 0)
 * - min_height:       minimum row height to reserve where possible (negative -> 0)
 * - current_weight:   this row's weight (normalized via layout_weight_effective)
 * - remaining_weight: sum of effective weights of all remaining rows (int64_t)
 *
 * Preserves stock equal-division truncation when weights are equal, reserves
 * min_height per remaining row whenever usable height allows, degrades smoothly
 * without starvation when cramped, and gives the last row the exact remainder. */
int layout_weight_row_height(int remaining_height, int remaining_rows,
		int inner_gap, int min_height, int current_weight,
		int64_t remaining_weight);

#endif /* DWL_LAYOUTS_WEIGHTS_H */
