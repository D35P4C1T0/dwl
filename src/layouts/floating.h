/*
 * Pure floating window geometry helpers (C1c).
 * See LICENSE file for copyright and license details.
 *
 * All operations use signed coordinates with int64_t intermediate arithmetic,
 * reject non-positive window/area dimensions or negative minimums without
 * mutating *out, and clamp outputs cleanly to int bounds.
 *
 * Caller usage example (e.g. from dwl.c keybinding adapters):
 *
 *   DwlFloatBox cur = { c->geom.x, c->geom.y, c->geom.width, c->geom.height };
 *   DwlFloatBox area = { m->w.x, m->w.y, m->w.width, m->w.height };
 *   DwlFloatBox next;
 *   int minw = 1 + 2 * (int)c->bw;
 *
 *   if (dwl_float_move(cur, dx, dy, area, &next))
 *       resize(c, (struct wlr_box){ next.x, next.y, next.width, next.height }, 0);
 *
 *   if (dwl_float_resize(cur, dw, dh, area, minw, minw, &next))
 *       resize(c, (struct wlr_box){ next.x, next.y, next.width, next.height }, 0);
 *
 *   if (dwl_float_center(cur, area, minw, minw, &next))
 *       resize(c, (struct wlr_box){ next.x, next.y, next.width, next.height }, 0);
 */
#ifndef DWL_LAYOUTS_FLOATING_H
#define DWL_LAYOUTS_FLOATING_H

#include <stdbool.h>

typedef struct {
	int x;
	int y;
	int width;
	int height;
} DwlFloatBox;

/*
 * Move a floating box by (dx, dy) and clamp its position against bounds.
 * Preserves box dimensions; oversized boxes (width > bounds.width or
 * height > bounds.height) pan between [bounds.edge - size, bounds.origin]
 * so the window stays covering the usable area without sliding off-screen.
 */
bool dwl_float_move(DwlFloatBox geom, int dx, int dy,
		DwlFloatBox bounds, DwlFloatBox *out);

/*
 * Resize a floating box by (dw, dh), clamping dimensions to
 * [eff_min, bounds.dim] (where eff_min = min(max(min_dim, 1), bounds.dim))
 * and pulling x/y inward if the resized box would extend past bounds.
 */
bool dwl_float_resize(DwlFloatBox geom, int dw, int dh,
		DwlFloatBox bounds, int min_width, int min_height,
		DwlFloatBox *out);

/*
 * Center a floating box within bounds, clamping undersized dimensions up to
 * eff_min and oversized dimensions down to bounds.width / bounds.height.
 */
bool dwl_float_center(DwlFloatBox geom, DwlFloatBox bounds,
		int min_width, int min_height, DwlFloatBox *out);

#endif /* DWL_LAYOUTS_FLOATING_H */
