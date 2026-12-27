/*
 * Pure four-way geometric neighbor selection (A1b).
 * See LICENSE file for copyright and license details.
 */
#include "direction.h"

#include <stddef.h>

typedef struct {
	int64_t p0;
	int64_t p1;
	int64_t o0;
	int64_t o1;
} ProjRect;

static bool
dir_valid(DwlDirection dir)
{
	return dir == DWL_DIR_LEFT || dir == DWL_DIR_RIGHT
		|| dir == DWL_DIR_UP || dir == DWL_DIR_DOWN;
}

static bool
rect_valid(DwlRect r)
{
	return r.width > 0 && r.height > 0;
}

/* Project rect so the search direction is always +primary. */
static ProjRect
project_rect(DwlDirection dir, DwlRect r)
{
	int64_t x0 = r.x;
	int64_t x1 = x0 + (int64_t)r.width;
	int64_t y0 = r.y;
	int64_t y1 = y0 + (int64_t)r.height;
	ProjRect p;

	switch (dir) {
	case DWL_DIR_RIGHT:
		p.p0 = x0;
		p.p1 = x1;
		p.o0 = y0;
		p.o1 = y1;
		break;
	case DWL_DIR_LEFT:
		p.p0 = -x1;
		p.p1 = -x0;
		p.o0 = y0;
		p.o1 = y1;
		break;
	case DWL_DIR_DOWN:
		p.p0 = y0;
		p.p1 = y1;
		p.o0 = x0;
		p.o1 = x1;
		break;
	case DWL_DIR_UP:
	default:
		p.p0 = -y1;
		p.p1 = -y0;
		p.o0 = x0;
		p.o1 = x1;
		break;
	}
	return p;
}

static int64_t
abs_diff_i64(int64_t a, int64_t b)
{
	return a >= b ? (a - b) : (b - a);
}

static bool
candidate_better(const DwlDirBest *cand, const DwlDirBest *cur)
{
	if (!cur->active)
		return true;
	if (cand->has_overlap != cur->has_overlap)
		return cand->has_overlap;
	if (cand->primary_score != cur->primary_score)
		return cand->primary_score < cur->primary_score;
	if (cand->align_score != cur->align_score)
		return cand->align_score < cur->align_score;
	if (cand->center_score != cur->center_score)
		return cand->center_score < cur->center_score;
	return cand->id < cur->id;
}

bool
dwl_dir_search_init(DwlDirSearch *s, DwlDirection dir,
		uint64_t origin_id, DwlRect origin, bool wrap)
{
	if (!s)
		return false;
	*s = (DwlDirSearch){0};
	if (!dir_valid(dir) || origin_id == 0 || !rect_valid(origin))
		return false;

	s->dir = dir;
	s->origin_id = origin_id;
	s->origin = origin;
	s->wrap = wrap;
	s->valid = true;
	return true;
}

void
dwl_dir_search_consider(DwlDirSearch *s, uint64_t candidate_id,
		DwlRect candidate)
{
	ProjRect o;
	ProjRect c;
	int64_t opc2;
	int64_t cpc2;
	int64_t ov_lo;
	int64_t ov_hi;
	DwlDirBest entry;

	if (!s || !s->valid || candidate_id == 0 || candidate_id == s->origin_id
			|| !rect_valid(candidate))
		return;

	o = project_rect(s->dir, s->origin);
	c = project_rect(s->dir, candidate);
	opc2 = o.p0 + o.p1;
	cpc2 = c.p0 + c.p1;
	if (cpc2 == opc2)
		return;

	ov_lo = c.o0 > o.o0 ? c.o0 : o.o0;
	ov_hi = c.o1 < o.o1 ? c.o1 : o.o1;

	entry.active = true;
	entry.id = candidate_id;
	entry.has_overlap = (ov_hi > ov_lo);
	entry.align_score = abs_diff_i64(c.o0 + c.o1, o.o0 + o.o1);

	if (cpc2 > opc2) {
		int64_t gap = c.p0 - o.p1;
		entry.primary_score = gap > 0 ? gap : 0;
		entry.center_score = cpc2 - opc2;
		if (candidate_better(&entry, &s->forward))
			s->forward = entry;
	} else if (s->wrap) {
		entry.primary_score = c.p0;
		entry.center_score = cpc2;
		if (candidate_better(&entry, &s->fallback))
			s->fallback = entry;
	}
}

bool
dwl_dir_search_finish(const DwlDirSearch *s, uint64_t *out_id)
{
	const DwlDirBest *best = NULL;

	if (!s || !s->valid)
		return false;
	if (s->forward.active)
		best = &s->forward;
	else if (s->wrap && s->fallback.active)
		best = &s->fallback;
	if (!best)
		return false;
	if (out_id)
		*out_id = best->id;
	return true;
}
