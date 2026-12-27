/*
 * Pure per-output tag view selection and history (D09).
 * See LICENSE file for copyright and license details.
 */
#include "tags.h"

#include <stddef.h>

static bool
view_equal(const DwlTagView *a, const DwlTagView *b)
{
	return a->mask == b->mask
		&& a->primary == b->primary
		&& a->all == b->all;
}

static bool
view_valid(const DwlTagView *v, uint32_t tag_count, uint32_t tag_mask)
{
	bool expect_all;

	if (v->mask == 0 || (v->mask & ~tag_mask) != 0)
		return false;
	expect_all = (tag_count > 1 && v->mask == tag_mask);
	if (v->all != expect_all)
		return false;
	if (v->primary >= tag_count)
		return false;
	if (v->all)
		return v->primary == 0;
	return (v->mask & dwl_tags_bit(v->primary)) != 0;
}

static bool
views_valid(const DwlTagViews *views)
{
	if (!views)
		return false;
	if (views->tag_count == 0 || views->tag_count > DWL_TAGS_MAX)
		return false;
	if (views->tag_mask != dwl_tags_mask_all(views->tag_count))
		return false;
	return view_valid(&views->cur, views->tag_count, views->tag_mask)
		&& view_valid(&views->prev, views->tag_count, views->tag_mask);
}

static DwlTagView
view_compute(const DwlTagView *from, uint32_t norm_mask,
		uint32_t tag_count, uint32_t tag_mask)
{
	DwlTagView next = {0};
	uint32_t lowest = 0;

	next.mask = norm_mask;
	if (tag_count > 1 && norm_mask == tag_mask) {
		next.primary = 0;
		next.all = true;
		return next;
	}

	next.all = false;
	if (!from->all && from->primary < tag_count
			&& (norm_mask & dwl_tags_bit(from->primary)) != 0) {
		next.primary = from->primary;
		return next;
	}

	dwl_tags_lowest_bit(norm_mask, tag_count, &lowest);
	next.primary = lowest;
	return next;
}

uint32_t
dwl_tags_mask_all(uint32_t tag_count)
{
	if (tag_count == 0 || tag_count > DWL_TAGS_MAX)
		return 0;
	return (1u << tag_count) - 1u;
}

uint32_t
dwl_tags_bit(uint32_t index)
{
	if (index >= DWL_TAGS_MAX)
		return 0;
	return 1u << index;
}

uint32_t
dwl_tags_normalize(uint32_t raw_mask, uint32_t tag_count)
{
	return raw_mask & dwl_tags_mask_all(tag_count);
}

bool
dwl_tags_lowest_bit(uint32_t mask, uint32_t tag_count, uint32_t *out_index)
{
	uint32_t norm = dwl_tags_normalize(mask, tag_count);
	uint32_t i;

	if (norm == 0)
		return false;
	for (i = 0; i < tag_count; i++) {
		if ((norm & (1u << i)) != 0) {
			if (out_index)
				*out_index = i;
			return true;
		}
	}
	return false;
}

DwlTagViewResult
dwl_tag_views_init(DwlTagViews *views, uint32_t tag_count)
{
	uint32_t mask;

	if (!views || tag_count == 0 || tag_count > DWL_TAGS_MAX)
		return DWL_TAG_VIEW_INVALID;

	mask = dwl_tags_mask_all(tag_count);
	*views = (DwlTagViews){
		.tag_count = tag_count,
		.tag_mask = mask,
		.cur = { .mask = 1u, .primary = 0, .all = false },
		.prev = { .mask = 1u, .primary = 0, .all = false },
	};
	return DWL_TAG_VIEW_CHANGED;
}

DwlTagViewResult
dwl_tag_views_select(DwlTagViews *views, uint32_t raw_mask)
{
	uint32_t norm;
	DwlTagView next;

	if (!views_valid(views))
		return DWL_TAG_VIEW_INVALID;

	norm = raw_mask & views->tag_mask;
	if (norm == 0)
		return DWL_TAG_VIEW_INVALID;
	if (norm == views->cur.mask)
		return DWL_TAG_VIEW_UNCHANGED;

	next = view_compute(&views->cur, norm, views->tag_count, views->tag_mask);
	views->prev = views->cur;
	views->cur = next;
	return DWL_TAG_VIEW_CHANGED;
}

DwlTagViewResult
dwl_tag_views_toggle(DwlTagViews *views, uint32_t raw_mask)
{
	uint32_t norm;
	uint32_t next_mask;

	if (!views_valid(views))
		return DWL_TAG_VIEW_INVALID;

	norm = raw_mask & views->tag_mask;
	if (norm == 0)
		return DWL_TAG_VIEW_INVALID;

	next_mask = views->cur.mask ^ norm;
	if (next_mask == 0)
		return DWL_TAG_VIEW_INVALID;

	views->cur = view_compute(&views->cur, next_mask,
			views->tag_count, views->tag_mask);
	return DWL_TAG_VIEW_CHANGED;
}

DwlTagViewResult
dwl_tag_views_previous(DwlTagViews *views)
{
	DwlTagView tmp;

	if (!views_valid(views))
		return DWL_TAG_VIEW_INVALID;
	if (view_equal(&views->cur, &views->prev))
		return DWL_TAG_VIEW_UNCHANGED;

	tmp = views->cur;
	views->cur = views->prev;
	views->prev = tmp;
	return DWL_TAG_VIEW_CHANGED;
}
