/*
 * Pure floating window geometry helpers (C1c).
 * See LICENSE file for copyright and license details.
 */
#include "floating.h"

#include <limits.h>
#include <stdint.h>

static bool
box_valid(DwlFloatBox b)
{
	return b.width > 0 && b.height > 0;
}

static int64_t
clamp_i64(int64_t v, int64_t lo, int64_t hi)
{
	if (v < lo)
		return lo;
	if (v > hi)
		return hi;
	return v;
}

static int
clamp_to_int(int64_t v)
{
	return (int)clamp_i64(v, INT_MIN, INT_MAX);
}

static int64_t
effective_min(int min_dim, int64_t max_dim)
{
	int64_t m = min_dim > 1 ? (int64_t)min_dim : 1;

	return m > max_dim ? max_dim : m;
}

/*
 * Clamp a 1D coordinate so:
 *  - fitting windows (size <= area_size) stay within [area_pos, area_pos + area_size - size]
 *  - oversized windows (size > area_size) stay within [area_pos + area_size - size, area_pos]
 */
static int
clamp_axis(int64_t pos, int64_t size, int64_t area_pos, int64_t area_size)
{
	int64_t end_pos = area_pos + area_size - size;
	int64_t lo = size <= area_size ? area_pos : end_pos;
	int64_t hi = size <= area_size ? end_pos : area_pos;

	return clamp_to_int(clamp_i64(pos, lo, hi));
}

bool
dwl_float_move(DwlFloatBox geom, int dx, int dy,
		DwlFloatBox bounds, DwlFloatBox *out)
{
	DwlFloatBox res;

	if (!out || !box_valid(geom) || !box_valid(bounds))
		return false;

	res.x = clamp_axis((int64_t)geom.x + (int64_t)dx,
			geom.width, bounds.x, bounds.width);
	res.y = clamp_axis((int64_t)geom.y + (int64_t)dy,
			geom.height, bounds.y, bounds.height);
	res.width = geom.width;
	res.height = geom.height;
	*out = res;
	return true;
}

bool
dwl_float_resize(DwlFloatBox geom, int dw, int dh,
		DwlFloatBox bounds, int min_width, int min_height,
		DwlFloatBox *out)
{
	int64_t min_w, min_h;
	int64_t new_w, new_h;
	DwlFloatBox res;

	if (!out || !box_valid(geom) || !box_valid(bounds)
			|| min_width < 0 || min_height < 0)
		return false;

	min_w = effective_min(min_width, bounds.width);
	min_h = effective_min(min_height, bounds.height);
	new_w = clamp_i64((int64_t)geom.width + (int64_t)dw, min_w, bounds.width);
	new_h = clamp_i64((int64_t)geom.height + (int64_t)dh, min_h, bounds.height);

	res.x = clamp_axis(geom.x, new_w, bounds.x, bounds.width);
	res.y = clamp_axis(geom.y, new_h, bounds.y, bounds.height);
	res.width = (int)new_w;
	res.height = (int)new_h;
	*out = res;
	return true;
}

bool
dwl_float_center(DwlFloatBox geom, DwlFloatBox bounds,
		int min_width, int min_height, DwlFloatBox *out)
{
	int64_t min_w, min_h;
	int64_t new_w, new_h;
	int64_t cx, cy;
	DwlFloatBox res;

	if (!out || !box_valid(geom) || !box_valid(bounds)
			|| min_width < 0 || min_height < 0)
		return false;

	min_w = effective_min(min_width, bounds.width);
	min_h = effective_min(min_height, bounds.height);
	new_w = clamp_i64(geom.width, min_w, bounds.width);
	new_h = clamp_i64(geom.height, min_h, bounds.height);

	cx = (int64_t)bounds.x + ((int64_t)bounds.width - new_w) / 2;
	cy = (int64_t)bounds.y + ((int64_t)bounds.height - new_h) / 2;

	res.x = clamp_to_int(cx);
	res.y = clamp_to_int(cy);
	res.width = (int)new_w;
	res.height = (int)new_h;
	*out = res;
	return true;
}
