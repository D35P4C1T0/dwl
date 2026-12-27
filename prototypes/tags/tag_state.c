/*
 * Standalone per-output tag state model for dwl (A0 prototype).
 * See LICENSE file for copyright and license details.
 */
#include "tag_state.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool
mfact_valid(float f)
{
	return !isnan(f) && f >= DWL_TAG_MFACT_MIN && f <= DWL_TAG_MFACT_MAX;
}

static bool
view_state_equal(const DwlViewState *a, const DwlViewState *b)
{
	return a->mask == b->mask
		&& a->primary_tag == b->primary_tag
		&& a->is_all_tags == b->is_all_tags;
}

static void
view_state_compute(DwlViewState *dst, const DwlViewState *prev_view,
		uint32_t norm_mask, uint32_t tag_count, uint32_t tag_mask)
{
	uint32_t lowest = 0;

	dst->mask = norm_mask;
	if (tag_count > 1 && norm_mask == tag_mask) {
		dst->is_all_tags = true;
		dst->primary_tag = 0;
		return;
	}

	dst->is_all_tags = false;
	if (prev_view && !prev_view->is_all_tags
			&& prev_view->primary_tag < tag_count
			&& (norm_mask & dwl_tag_bit(prev_view->primary_tag)) != 0) {
		dst->primary_tag = prev_view->primary_tag;
		return;
	}

	dwl_tag_lowest_bit(norm_mask, tag_count, &lowest);
	dst->primary_tag = lowest;
}

uint32_t
dwl_tag_mask_all(uint32_t tag_count)
{
	if (tag_count == 0 || tag_count > DWL_TAG_MAX_COUNT)
		return 0;
	return (1u << tag_count) - 1u;
}

uint32_t
dwl_tag_bit(uint32_t tag_index)
{
	if (tag_index >= DWL_TAG_MAX_COUNT)
		return 0;
	return 1u << tag_index;
}

uint32_t
dwl_tag_normalize_mask(uint32_t raw_mask, uint32_t tag_count)
{
	return raw_mask & dwl_tag_mask_all(tag_count);
}

bool
dwl_tag_lowest_bit(uint32_t mask, uint32_t tag_count, uint32_t *out_index)
{
	uint32_t norm;
	uint32_t i;

	norm = dwl_tag_normalize_mask(mask, tag_count);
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

const char *
dwl_tag_status_str(DwlTagStatus status)
{
	switch (status) {
	case DWL_TAG_OK:
		return "OK";
	case DWL_TAG_NO_CHANGE:
		return "NO_CHANGE";
	case DWL_TAG_ERR_INVALID_ARG:
		return "ERR_INVALID_ARG";
	case DWL_TAG_ERR_EMPTY_MASK:
		return "ERR_EMPTY_MASK";
	case DWL_TAG_ERR_NOT_FOUND:
		return "ERR_NOT_FOUND";
	case DWL_TAG_ERR_CAPACITY:
		return "ERR_CAPACITY";
	}
	return "UNKNOWN";
}

DwlTagStatus
dwl_output_tags_init(DwlOutputTags *ot, DwlOutputId output_id,
		const DwlTagDefaults *defaults)
{
	DwlTagProfile base;
	uint32_t i;

	if (!ot || !defaults || output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;
	if (defaults->tag_count == 0 || defaults->tag_count > DWL_TAG_MAX_COUNT)
		return DWL_TAG_ERR_INVALID_ARG;
	if (defaults->layout_count == 0)
		return DWL_TAG_ERR_INVALID_ARG;
	if (defaults->layouts[0] >= defaults->layout_count
			|| defaults->layouts[1] >= defaults->layout_count)
		return DWL_TAG_ERR_INVALID_ARG;
	if (defaults->sel_layout > 1)
		return DWL_TAG_ERR_INVALID_ARG;
	if (!mfact_valid(defaults->mfact))
		return DWL_TAG_ERR_INVALID_ARG;
	if (defaults->nmaster < 0 || defaults->gap_px < 0)
		return DWL_TAG_ERR_INVALID_ARG;

	memset(ot, 0, sizeof(*ot));
	ot->output_id = output_id;
	ot->tag_count = defaults->tag_count;
	ot->tag_mask = dwl_tag_mask_all(defaults->tag_count);
	ot->layout_count = defaults->layout_count;

	ot->cur.mask = dwl_tag_bit(0);
	ot->cur.primary_tag = 0;
	ot->cur.is_all_tags = false;
	ot->prev = ot->cur;

	base.layouts[0] = defaults->layouts[0];
	base.layouts[1] = defaults->layouts[1];
	base.sel_layout = defaults->sel_layout;
	base.mfact = defaults->mfact;
	base.nmaster = defaults->nmaster;
	base.gaps_enabled = defaults->gaps_enabled ? 1 : 0;
	base.gap_px = defaults->gap_px;
	base.last_focus = DWL_TAG_CLIENT_NONE;

	ot->all_profile = base;
	for (i = 0; i < ot->tag_count; i++)
		ot->tags[i] = base;

	return DWL_TAG_OK;
}

const DwlTagProfile *
dwl_output_tags_active_profile(const DwlOutputTags *ot)
{
	if (!ot || ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT)
		return NULL;
	if (ot->cur.is_all_tags)
		return &ot->all_profile;
	if (ot->cur.primary_tag >= ot->tag_count)
		return NULL;
	return &ot->tags[ot->cur.primary_tag];
}

DwlTagProfile *
dwl_output_tags_active_profile_mut(DwlOutputTags *ot)
{
	if (!ot || ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT)
		return NULL;
	if (ot->cur.is_all_tags)
		return &ot->all_profile;
	if (ot->cur.primary_tag >= ot->tag_count)
		return NULL;
	return &ot->tags[ot->cur.primary_tag];
}

const DwlTagProfile *
dwl_output_tags_profile_for_tag(const DwlOutputTags *ot, uint32_t tag_index)
{
	if (!ot || tag_index >= ot->tag_count || ot->tag_count > DWL_TAG_MAX_COUNT)
		return NULL;
	return &ot->tags[tag_index];
}

DwlTagStatus
dwl_output_tags_view(DwlOutputTags *ot, uint32_t raw_mask)
{
	uint32_t norm;
	DwlViewState next;

	if (!ot || ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT)
		return DWL_TAG_ERR_INVALID_ARG;

	norm = raw_mask & ot->tag_mask;
	if (norm == 0)
		return DWL_TAG_ERR_EMPTY_MASK;
	if (norm == ot->cur.mask)
		return DWL_TAG_NO_CHANGE;

	view_state_compute(&next, &ot->cur, norm, ot->tag_count, ot->tag_mask);
	ot->prev = ot->cur;
	ot->cur = next;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_view_previous(DwlOutputTags *ot)
{
	DwlViewState tmp;

	if (!ot || ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT)
		return DWL_TAG_ERR_INVALID_ARG;
	if (view_state_equal(&ot->cur, &ot->prev))
		return DWL_TAG_NO_CHANGE;

	tmp = ot->cur;
	ot->cur = ot->prev;
	ot->prev = tmp;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_view_arg(DwlOutputTags *ot, uint32_t raw_arg_ui)
{
	if (!ot)
		return DWL_TAG_ERR_INVALID_ARG;
	if (raw_arg_ui == 0)
		return dwl_output_tags_view_previous(ot);
	return dwl_output_tags_view(ot, raw_arg_ui);
}

DwlTagStatus
dwl_output_tags_toggleview(DwlOutputTags *ot, uint32_t raw_mask)
{
	uint32_t norm;
	uint32_t next_mask;
	DwlViewState next;

	if (!ot || ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT)
		return DWL_TAG_ERR_INVALID_ARG;

	norm = raw_mask & ot->tag_mask;
	if (norm == 0)
		return DWL_TAG_ERR_EMPTY_MASK;

	next_mask = ot->cur.mask ^ norm;
	if (next_mask == 0)
		return DWL_TAG_ERR_EMPTY_MASK;

	/* toggleview mutates the active view in place; prev stays intact for Alt+Tab */
	view_state_compute(&next, &ot->cur, next_mask, ot->tag_count, ot->tag_mask);
	ot->cur = next;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_set_layout(DwlOutputTags *ot, uint32_t layout_id)
{
	DwlTagProfile *p;

	if (!ot || layout_id >= ot->layout_count)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;
	if (p->layouts[p->sel_layout] == layout_id)
		return DWL_TAG_NO_CHANGE;

	p->sel_layout ^= 1u;
	p->layouts[p->sel_layout] = layout_id;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_toggle_layout(DwlOutputTags *ot)
{
	DwlTagProfile *p;
	uint32_t cur_lt;
	uint32_t alt_lt;

	if (!ot)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	cur_lt = p->layouts[p->sel_layout];
	alt_lt = p->layouts[p->sel_layout ^ 1u];
	p->sel_layout ^= 1u;
	return cur_lt == alt_lt ? DWL_TAG_NO_CHANGE : DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_set_mfact(DwlOutputTags *ot, float value)
{
	DwlTagProfile *p;

	if (!ot || !mfact_valid(value))
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;
	if (p->mfact == value)
		return DWL_TAG_NO_CHANGE;

	p->mfact = value;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_adjust_mfact(DwlOutputTags *ot, float delta)
{
	DwlTagProfile *p;
	float next;

	if (!ot || isnan(delta))
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	next = p->mfact + delta;
	if (!mfact_valid(next))
		return DWL_TAG_ERR_INVALID_ARG;
	if (next == p->mfact)
		return DWL_TAG_NO_CHANGE;

	p->mfact = next;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_inc_nmaster(DwlOutputTags *ot, int delta)
{
	DwlTagProfile *p;
	int64_t next;

	if (!ot)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	next = (int64_t)p->nmaster + (int64_t)delta;
	if (next < 0)
		next = 0;
	if (next > INT_MAX)
		next = INT_MAX;

	if ((int)next == p->nmaster)
		return DWL_TAG_NO_CHANGE;

	p->nmaster = (int)next;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_set_gaps(DwlOutputTags *ot, int enabled, int gap_px)
{
	DwlTagProfile *p;
	int norm_enabled;

	if (!ot || gap_px < 0)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	norm_enabled = enabled ? 1 : 0;
	if (p->gaps_enabled == norm_enabled && p->gap_px == gap_px)
		return DWL_TAG_NO_CHANGE;

	p->gaps_enabled = norm_enabled;
	p->gap_px = gap_px;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_toggle_gaps(DwlOutputTags *ot)
{
	DwlTagProfile *p;

	if (!ot)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	p->gaps_enabled = p->gaps_enabled ? 0 : 1;
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_output_tags_adjust_gaps(DwlOutputTags *ot, int delta)
{
	DwlTagProfile *p;
	int64_t next;

	if (!ot)
		return DWL_TAG_ERR_INVALID_ARG;

	p = dwl_output_tags_active_profile_mut(ot);
	if (!p)
		return DWL_TAG_ERR_INVALID_ARG;

	next = (int64_t)p->gap_px + (int64_t)delta;
	if (next < 0)
		next = 0;
	if (next > INT_MAX)
		next = INT_MAX;

	if ((int)next == p->gap_px)
		return DWL_TAG_NO_CHANGE;

	p->gap_px = (int)next;
	return DWL_TAG_OK;
}

void
dwl_output_tags_record_focus(DwlOutputTags *ot, DwlClientId client_id)
{
	DwlTagProfile *p = dwl_output_tags_active_profile_mut(ot);
	if (p)
		p->last_focus = client_id;
}

void
dwl_output_tags_forget_client(DwlOutputTags *ot, DwlClientId client_id)
{
	uint32_t i;

	if (!ot || client_id == DWL_TAG_CLIENT_NONE)
		return;
	if (ot->all_profile.last_focus == client_id)
		ot->all_profile.last_focus = DWL_TAG_CLIENT_NONE;
	for (i = 0; i < ot->tag_count; i++) {
		if (ot->tags[i].last_focus == client_id)
			ot->tags[i].last_focus = DWL_TAG_CLIENT_NONE;
	}
}

/* ---------- Multi-output / client world model ---------- */

static int
world_find_output_idx(const DwlTagWorld *w, DwlOutputId output_id)
{
	int i;

	if (!w || output_id == DWL_TAG_OUTPUT_NONE)
		return -1;
	for (i = 0; i < DWL_WORLD_MAX_OUTPUTS; i++) {
		if (w->output_active[i] && w->outputs[i].output_id == output_id)
			return i;
	}
	return -1;
}

static int
world_find_client_idx(const DwlTagWorld *w, DwlClientId client_id)
{
	int i;

	if (!w || client_id == DWL_TAG_CLIENT_NONE)
		return -1;
	for (i = 0; i < DWL_WORLD_MAX_CLIENTS; i++) {
		if (w->clients[i].active && w->clients[i].id == client_id)
			return i;
	}
	return -1;
}

static bool
client_visible_on(const DwlTagClient *c, const DwlOutputTags *ot)
{
	return c && ot && c->active && c->output_id == ot->output_id
		&& (c->tags & ot->cur.mask) != 0;
}

static void
list_prepend(DwlClientId *arr, size_t *count, DwlClientId id)
{
	if (*count >= DWL_WORLD_MAX_CLIENTS)
		return;
	if (*count > 0)
		memmove(&arr[1], &arr[0], (*count) * sizeof(arr[0]));
	arr[0] = id;
	(*count)++;
}

static void
list_remove(DwlClientId *arr, size_t *count, DwlClientId id)
{
	size_t i;

	for (i = 0; i < *count; i++) {
		if (arr[i] == id) {
			if (i + 1 < *count)
				memmove(&arr[i], &arr[i + 1], (*count - i - 1) * sizeof(arr[0]));
			(*count)--;
			return;
		}
	}
}

static void
list_promote_front(DwlClientId *arr, size_t *count, DwlClientId id)
{
	list_remove(arr, count, id);
	list_prepend(arr, count, id);
}

static DwlClientId
find_top_visible_fullscreen(const DwlTagWorld *w, const DwlOutputTags *ot)
{
	size_t i;

	for (i = 0; i < w->focus_count; i++) {
		int cidx = world_find_client_idx(w, w->focus_order[i]);
		if (cidx >= 0 && client_visible_on(&w->clients[cidx], ot)
				&& w->clients[cidx].is_fullscreen)
			return w->clients[cidx].id;
	}
	return DWL_TAG_CLIENT_NONE;
}

static bool
client_focus_eligible(const DwlTagClient *c, const DwlOutputTags *ot,
		DwlClientId top_fs)
{
	if (!client_visible_on(c, ot))
		return false;
	if (top_fs == DWL_TAG_CLIENT_NONE)
		return true;
	return c->id == top_fs || c->parent_id == top_fs;
}

void
dwl_world_init(DwlTagWorld *w)
{
	if (!w)
		return;
	memset(w, 0, sizeof(*w));
}

const DwlOutputTags *
dwl_world_get_output(const DwlTagWorld *w, DwlOutputId output_id)
{
	int idx = world_find_output_idx(w, output_id);
	return idx >= 0 ? &w->outputs[idx] : NULL;
}

DwlOutputTags *
dwl_world_get_output_mut(DwlTagWorld *w, DwlOutputId output_id)
{
	int idx = world_find_output_idx(w, output_id);
	return idx >= 0 ? &w->outputs[idx] : NULL;
}

const DwlTagClient *
dwl_world_get_client(const DwlTagWorld *w, DwlClientId client_id)
{
	int idx = world_find_client_idx(w, client_id);
	return idx >= 0 ? &w->clients[idx] : NULL;
}

DwlClientId
dwl_world_resolve_focus(DwlTagWorld *w, DwlOutputId output_id)
{
	DwlOutputTags *ot;
	DwlTagProfile *p;
	DwlClientId top_fs;
	DwlClientId chosen = DWL_TAG_CLIENT_NONE;
	size_t i;

	if (!w)
		return DWL_TAG_CLIENT_NONE;

	ot = dwl_world_get_output_mut(w, output_id);
	if (!ot) {
		if (w->selected_output == DWL_TAG_OUTPUT_NONE
				|| w->selected_output == output_id)
			w->focused_client = DWL_TAG_CLIENT_NONE;
		return DWL_TAG_CLIENT_NONE;
	}

	p = dwl_output_tags_active_profile_mut(ot);
	top_fs = find_top_visible_fullscreen(w, ot);

	/* 1. Prefer the active profile's remembered last_focus if live and eligible */
	if (p && p->last_focus != DWL_TAG_CLIENT_NONE) {
		int cidx = world_find_client_idx(w, p->last_focus);
		if (cidx >= 0 && client_focus_eligible(&w->clients[cidx], ot, top_fs))
			chosen = w->clients[cidx].id;
	}

	/* 2. Fallback to MRU focus_order if last_focus disappeared or is hidden */
	if (chosen == DWL_TAG_CLIENT_NONE) {
		for (i = 0; i < w->focus_count; i++) {
			int cidx = world_find_client_idx(w, w->focus_order[i]);
			if (cidx >= 0 && client_focus_eligible(&w->clients[cidx], ot, top_fs)) {
				chosen = w->clients[cidx].id;
				break;
			}
		}
	}

	if (p)
		p->last_focus = chosen;

	if (output_id == w->selected_output) {
		w->focused_client = chosen;
		if (chosen != DWL_TAG_CLIENT_NONE)
			list_promote_front(w->focus_order, &w->focus_count, chosen);
	}

	return chosen;
}

DwlTagStatus
dwl_world_add_output(DwlTagWorld *w, DwlOutputId output_id,
		const DwlTagDefaults *defaults)
{
	int free_idx = -1;
	int i;
	DwlTagStatus st;

	if (!w || !defaults || output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;
	if (world_find_output_idx(w, output_id) >= 0)
		return DWL_TAG_ERR_CAPACITY;

	for (i = 0; i < DWL_WORLD_MAX_OUTPUTS; i++) {
		if (!w->output_active[i]) {
			free_idx = i;
			break;
		}
	}
	if (free_idx < 0)
		return DWL_TAG_ERR_CAPACITY;

	st = dwl_output_tags_init(&w->outputs[free_idx], output_id, defaults);
	if (st != DWL_TAG_OK)
		return st;
	w->output_active[free_idx] = true;

	if (w->selected_output == DWL_TAG_OUTPUT_NONE) {
		w->selected_output = output_id;
		/* Reattach detached clients, preserving valid tags or falling back to cur.mask */
		for (i = 0; i < DWL_WORLD_MAX_CLIENTS; i++) {
			if (w->clients[i].active
					&& w->clients[i].output_id == DWL_TAG_OUTPUT_NONE) {
				uint32_t norm = w->clients[i].tags & w->outputs[free_idx].tag_mask;
				w->clients[i].output_id = output_id;
				w->clients[i].tags = norm ? norm : w->outputs[free_idx].cur.mask;
			}
		}
		dwl_world_resolve_focus(w, output_id);
	}

	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_remove_output(DwlTagWorld *w, DwlOutputId output_id)
{
	int idx;
	int i;
	DwlOutputId fallback = DWL_TAG_OUTPUT_NONE;
	DwlOutputTags *fb_ot = NULL;

	if (!w || output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	idx = world_find_output_idx(w, output_id);
	if (idx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	w->output_active[idx] = false;

	if (w->selected_output == output_id) {
		w->selected_output = DWL_TAG_OUTPUT_NONE;
		for (i = 0; i < DWL_WORLD_MAX_OUTPUTS; i++) {
			if (w->output_active[i]) {
				w->selected_output = w->outputs[i].output_id;
				break;
			}
		}
	}
	fallback = w->selected_output;
	if (fallback != DWL_TAG_OUTPUT_NONE)
		fb_ot = dwl_world_get_output_mut(w, fallback);

	/* Migrate clients off the removed output, mirroring closemon() */
	for (i = 0; i < DWL_WORLD_MAX_CLIENTS; i++) {
		if (!w->clients[i].active || w->clients[i].output_id != output_id)
			continue;
		if (fb_ot) {
			uint32_t norm = w->clients[i].tags & fb_ot->tag_mask;
			w->clients[i].output_id = fallback;
			w->clients[i].tags = norm ? norm : fb_ot->cur.mask;
		} else {
			/* No remaining outputs: detach but preserve tags for future reattach */
			w->clients[i].output_id = DWL_TAG_OUTPUT_NONE;
		}
	}

	memset(&w->outputs[idx], 0, sizeof(w->outputs[idx]));

	if (w->selected_output != DWL_TAG_OUTPUT_NONE)
		dwl_world_resolve_focus(w, w->selected_output);
	else
		w->focused_client = DWL_TAG_CLIENT_NONE;

	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_select_output(DwlTagWorld *w, DwlOutputId output_id)
{
	if (!w || output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;
	if (world_find_output_idx(w, output_id) < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	w->selected_output = output_id;
	dwl_world_resolve_focus(w, output_id);
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_map_client(DwlTagWorld *w, DwlClientId client_id,
		DwlOutputId output_id, uint32_t raw_tags, DwlClientId parent_id,
		bool is_floating, bool is_fullscreen)
{
	DwlOutputTags *ot;
	int free_idx = -1;
	int i;
	uint32_t resolved_tags;
	DwlClientId top_fs;

	if (!w || client_id == DWL_TAG_CLIENT_NONE || output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;
	if (world_find_client_idx(w, client_id) >= 0)
		return DWL_TAG_ERR_CAPACITY;

	ot = dwl_world_get_output_mut(w, output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	if (raw_tags == 0) {
		resolved_tags = ot->cur.mask;
	} else {
		resolved_tags = raw_tags & ot->tag_mask;
		if (resolved_tags == 0)
			return DWL_TAG_ERR_EMPTY_MASK;
	}

	for (i = 0; i < DWL_WORLD_MAX_CLIENTS; i++) {
		if (!w->clients[i].active) {
			free_idx = i;
			break;
		}
	}
	if (free_idx < 0)
		return DWL_TAG_ERR_CAPACITY;

	w->clients[free_idx].id = client_id;
	w->clients[free_idx].output_id = output_id;
	w->clients[free_idx].tags = resolved_tags;
	w->clients[free_idx].parent_id = parent_id;
	w->clients[free_idx].is_floating = is_floating;
	w->clients[free_idx].is_fullscreen = is_fullscreen;
	w->clients[free_idx].active = true;

	list_prepend(w->tiling_order, &w->tiling_count, client_id);
	list_prepend(w->focus_order, &w->focus_count, client_id);

	/*
	 * A newly mapped client visible on its output takes focus unless blocked
	 * by an existing fullscreen client (matching mapnotify -> setmon -> focustop).
	 */
	top_fs = find_top_visible_fullscreen(w, ot);
	if (client_focus_eligible(&w->clients[free_idx], ot, top_fs))
		dwl_output_tags_record_focus(ot, client_id);

	if (output_id == w->selected_output)
		dwl_world_resolve_focus(w, output_id);

	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_unmap_client(DwlTagWorld *w, DwlClientId client_id)
{
	int cidx;
	int i;
	DwlOutputId old_out;

	if (!w || client_id == DWL_TAG_CLIENT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	cidx = world_find_client_idx(w, client_id);
	if (cidx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	old_out = w->clients[cidx].output_id;
	w->clients[cidx].active = false;
	memset(&w->clients[cidx], 0, sizeof(w->clients[cidx]));

	list_remove(w->tiling_order, &w->tiling_count, client_id);
	list_remove(w->focus_order, &w->focus_count, client_id);

	for (i = 0; i < DWL_WORLD_MAX_OUTPUTS; i++) {
		if (w->output_active[i])
			dwl_output_tags_forget_client(&w->outputs[i], client_id);
	}

	if (old_out != DWL_TAG_OUTPUT_NONE && old_out != w->selected_output)
		dwl_world_resolve_focus(w, old_out);
	if (w->selected_output != DWL_TAG_OUTPUT_NONE)
		dwl_world_resolve_focus(w, w->selected_output);
	else
		w->focused_client = DWL_TAG_CLIENT_NONE;

	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_focus_client(DwlTagWorld *w, DwlClientId client_id)
{
	int cidx;
	DwlOutputTags *ot;
	DwlClientId top_fs;

	if (!w || client_id == DWL_TAG_CLIENT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	cidx = world_find_client_idx(w, client_id);
	if (cidx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	ot = dwl_world_get_output_mut(w, w->clients[cidx].output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	top_fs = find_top_visible_fullscreen(w, ot);
	if (!client_focus_eligible(&w->clients[cidx], ot, top_fs))
		return DWL_TAG_ERR_INVALID_ARG;

	w->selected_output = ot->output_id;
	w->focused_client = client_id;
	dwl_output_tags_record_focus(ot, client_id);
	list_promote_front(w->focus_order, &w->focus_count, client_id);
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_tag_client(DwlTagWorld *w, DwlClientId client_id, uint32_t raw_mask)
{
	int cidx;
	DwlOutputTags *ot;
	uint32_t norm;

	if (!w || client_id == DWL_TAG_CLIENT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	cidx = world_find_client_idx(w, client_id);
	if (cidx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	ot = dwl_world_get_output_mut(w, w->clients[cidx].output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	norm = raw_mask & ot->tag_mask;
	if (norm == 0)
		return DWL_TAG_ERR_EMPTY_MASK;
	if (w->clients[cidx].tags == norm)
		return DWL_TAG_NO_CHANGE;

	w->clients[cidx].tags = norm;
	dwl_world_resolve_focus(w, ot->output_id);
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_toggletag_client(DwlTagWorld *w, DwlClientId client_id,
		uint32_t raw_mask)
{
	int cidx;
	DwlOutputTags *ot;
	uint32_t norm;
	uint32_t next_tags;

	if (!w || client_id == DWL_TAG_CLIENT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	cidx = world_find_client_idx(w, client_id);
	if (cidx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	ot = dwl_world_get_output_mut(w, w->clients[cidx].output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	norm = raw_mask & ot->tag_mask;
	if (norm == 0)
		return DWL_TAG_ERR_EMPTY_MASK;

	next_tags = w->clients[cidx].tags ^ norm;
	if (next_tags == 0)
		return DWL_TAG_ERR_EMPTY_MASK;

	w->clients[cidx].tags = next_tags;
	dwl_world_resolve_focus(w, ot->output_id);
	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_move_client_output(DwlTagWorld *w, DwlClientId client_id,
		DwlOutputId dst_output_id, uint32_t raw_newtags)
{
	int cidx;
	DwlOutputId old_output_id;
	DwlOutputTags *old_ot;
	DwlOutputTags *dst_ot;
	uint32_t resolved_tags;

	if (!w || client_id == DWL_TAG_CLIENT_NONE
			|| dst_output_id == DWL_TAG_OUTPUT_NONE)
		return DWL_TAG_ERR_INVALID_ARG;

	cidx = world_find_client_idx(w, client_id);
	if (cidx < 0)
		return DWL_TAG_ERR_NOT_FOUND;

	dst_ot = dwl_world_get_output_mut(w, dst_output_id);
	if (!dst_ot)
		return DWL_TAG_ERR_NOT_FOUND;

	old_output_id = w->clients[cidx].output_id;
	if (old_output_id == dst_output_id)
		return DWL_TAG_NO_CHANGE;

	if (raw_newtags == 0) {
		resolved_tags = dst_ot->cur.mask;
	} else {
		resolved_tags = raw_newtags & dst_ot->tag_mask;
		if (resolved_tags == 0)
			return DWL_TAG_ERR_EMPTY_MASK;
	}

	old_ot = dwl_world_get_output_mut(w, old_output_id);
	if (old_ot)
		dwl_output_tags_forget_client(old_ot, client_id);

	w->clients[cidx].output_id = dst_output_id;
	w->clients[cidx].tags = resolved_tags;

	if (old_ot)
		dwl_world_resolve_focus(w, old_output_id);
	dwl_world_resolve_focus(w, dst_output_id);
	if (w->selected_output != DWL_TAG_OUTPUT_NONE
			&& w->selected_output != old_output_id
			&& w->selected_output != dst_output_id)
		dwl_world_resolve_focus(w, w->selected_output);

	return DWL_TAG_OK;
}

DwlTagStatus
dwl_world_view(DwlTagWorld *w, DwlOutputId output_id, uint32_t raw_mask)
{
	DwlOutputTags *ot;
	DwlTagStatus st;

	if (!w)
		return DWL_TAG_ERR_INVALID_ARG;
	ot = dwl_world_get_output_mut(w, output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	st = dwl_output_tags_view(ot, raw_mask);
	if (st == DWL_TAG_OK)
		dwl_world_resolve_focus(w, output_id);
	return st;
}

DwlTagStatus
dwl_world_view_previous(DwlTagWorld *w, DwlOutputId output_id)
{
	DwlOutputTags *ot;
	DwlTagStatus st;

	if (!w)
		return DWL_TAG_ERR_INVALID_ARG;
	ot = dwl_world_get_output_mut(w, output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	st = dwl_output_tags_view_previous(ot);
	if (st == DWL_TAG_OK)
		dwl_world_resolve_focus(w, output_id);
	return st;
}

DwlTagStatus
dwl_world_toggleview(DwlTagWorld *w, DwlOutputId output_id, uint32_t raw_mask)
{
	DwlOutputTags *ot;
	DwlTagStatus st;

	if (!w)
		return DWL_TAG_ERR_INVALID_ARG;
	ot = dwl_world_get_output_mut(w, output_id);
	if (!ot)
		return DWL_TAG_ERR_NOT_FOUND;

	st = dwl_output_tags_toggleview(ot, raw_mask);
	if (st == DWL_TAG_OK)
		dwl_world_resolve_focus(w, output_id);
	return st;
}

size_t
dwl_world_collect_visible(const DwlTagWorld *w, DwlOutputId output_id,
		DwlClientId *out_ids, size_t cap)
{
	const DwlOutputTags *ot;
	size_t i;
	size_t n = 0;

	if (!w)
		return 0;
	ot = dwl_world_get_output(w, output_id);
	if (!ot)
		return 0;

	for (i = 0; i < w->tiling_count; i++) {
		int cidx = world_find_client_idx(w, w->tiling_order[i]);
		if (cidx >= 0 && client_visible_on(&w->clients[cidx], ot)) {
			if (out_ids && n < cap)
				out_ids[n] = w->clients[cidx].id;
			n++;
		}
	}
	return n;
}

static bool
check_profile_invariant(const DwlTagProfile *p, uint32_t layout_count,
		char *err_buf, size_t err_cap)
{
	if (p->sel_layout > 1) {
		snprintf(err_buf, err_cap, "sel_layout out of range: %u", p->sel_layout);
		return false;
	}
	if (p->layouts[0] >= layout_count || p->layouts[1] >= layout_count) {
		snprintf(err_buf, err_cap, "layout index out of range");
		return false;
	}
	if (!mfact_valid(p->mfact)) {
		snprintf(err_buf, err_cap, "mfact out of range: %f", (double)p->mfact);
		return false;
	}
	if (p->nmaster < 0 || p->gap_px < 0) {
		snprintf(err_buf, err_cap, "negative nmaster or gap_px");
		return false;
	}
	return true;
}

static bool
check_view_invariant(const DwlViewState *v, uint32_t tag_count,
		uint32_t tag_mask, char *err_buf, size_t err_cap)
{
	bool expect_all;

	if (v->mask == 0 || (v->mask & ~tag_mask) != 0) {
		snprintf(err_buf, err_cap, "invalid view mask 0x%x (tag_mask 0x%x)",
				v->mask, tag_mask);
		return false;
	}
	expect_all = (tag_count > 1 && v->mask == tag_mask);
	if (v->is_all_tags != expect_all) {
		snprintf(err_buf, err_cap, "is_all_tags mismatch for mask 0x%x", v->mask);
		return false;
	}
	if (v->primary_tag >= tag_count) {
		snprintf(err_buf, err_cap, "primary_tag %u >= tag_count %u",
				v->primary_tag, tag_count);
		return false;
	}
	if (!v->is_all_tags && (v->mask & dwl_tag_bit(v->primary_tag)) == 0) {
		snprintf(err_buf, err_cap, "primary_tag %u not set in mask 0x%x",
				v->primary_tag, v->mask);
		return false;
	}
	return true;
}

bool
dwl_world_check_invariants(const DwlTagWorld *w, char *err_buf, size_t err_cap)
{
	int i;
	size_t active_clients = 0;
	size_t j;

	if (!w) {
		snprintf(err_buf, err_cap, "NULL world");
		return false;
	}

	for (i = 0; i < DWL_WORLD_MAX_OUTPUTS; i++) {
		const DwlOutputTags *ot;
		uint32_t t;

		if (!w->output_active[i])
			continue;
		ot = &w->outputs[i];
		if (ot->output_id == DWL_TAG_OUTPUT_NONE) {
			snprintf(err_buf, err_cap, "active output with ID 0");
			return false;
		}
		if (ot->tag_count == 0 || ot->tag_count > DWL_TAG_MAX_COUNT
				|| ot->tag_mask != dwl_tag_mask_all(ot->tag_count)) {
			snprintf(err_buf, err_cap, "invalid tag_count/tag_mask");
			return false;
		}
		if (!check_view_invariant(&ot->cur, ot->tag_count, ot->tag_mask,
				err_buf, err_cap))
			return false;
		if (!check_view_invariant(&ot->prev, ot->tag_count, ot->tag_mask,
				err_buf, err_cap))
			return false;
		if (!check_profile_invariant(&ot->all_profile, ot->layout_count,
				err_buf, err_cap))
			return false;
		for (t = 0; t < ot->tag_count; t++) {
			if (!check_profile_invariant(&ot->tags[t], ot->layout_count,
					err_buf, err_cap))
				return false;
		}
	}

	for (i = 0; i < DWL_WORLD_MAX_CLIENTS; i++) {
		const DwlTagClient *c = &w->clients[i];
		if (!c->active)
			continue;
		active_clients++;
		if (c->id == DWL_TAG_CLIENT_NONE || c->tags == 0) {
			snprintf(err_buf, err_cap, "active client with invalid ID or empty tags");
			return false;
		}
		if (c->output_id != DWL_TAG_OUTPUT_NONE) {
			const DwlOutputTags *ot = dwl_world_get_output(w, c->output_id);
			if (!ot) {
				snprintf(err_buf, err_cap, "client on missing output");
				return false;
			}
			if ((c->tags & ~ot->tag_mask) != 0) {
				snprintf(err_buf, err_cap, "client tags exceed output tag_mask");
				return false;
			}
		}
	}

	if (w->tiling_count != active_clients || w->focus_count != active_clients) {
		snprintf(err_buf, err_cap, "order list count mismatch");
		return false;
	}

	for (j = 0; j < w->tiling_count; j++) {
		size_t k;
		if (world_find_client_idx(w, w->tiling_order[j]) < 0
				|| world_find_client_idx(w, w->focus_order[j]) < 0) {
			snprintf(err_buf, err_cap, "dangling client ID in order list");
			return false;
		}
		for (k = j + 1; k < w->tiling_count; k++) {
			if (w->tiling_order[j] == w->tiling_order[k]
					|| w->focus_order[j] == w->focus_order[k]) {
				snprintf(err_buf, err_cap, "duplicate client ID in order list");
				return false;
			}
		}
	}

	if (w->selected_output == DWL_TAG_OUTPUT_NONE) {
		if (w->focused_client != DWL_TAG_CLIENT_NONE) {
			snprintf(err_buf, err_cap, "focused_client set without selected_output");
			return false;
		}
	} else {
		const DwlOutputTags *sel = dwl_world_get_output(w, w->selected_output);
		if (!sel) {
			snprintf(err_buf, err_cap, "selected_output not active");
			return false;
		}
		if (w->focused_client != DWL_TAG_CLIENT_NONE) {
			const DwlTagClient *fc = dwl_world_get_client(w, w->focused_client);
			if (!fc || !client_visible_on(fc, sel)) {
				snprintf(err_buf, err_cap, "focused_client not live or not visible");
				return false;
			}
		} else {
			DwlClientId vis[DWL_WORLD_MAX_CLIENTS];
			if (dwl_world_collect_visible(w, w->selected_output, vis,
					DWL_WORLD_MAX_CLIENTS) > 0) {
				snprintf(err_buf, err_cap, "focused_client is NONE while visible clients exist");
				return false;
			}
		}
	}

	return true;
}
