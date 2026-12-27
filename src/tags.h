/*
 * Pure per-output tag view selection and history (D09).
 * See LICENSE file for copyright and license details.
 *
 * Caller owns DwlTagViews and any per-tag profiles or focus state.
 * No dynamic allocation, client registry, or wlroots dependencies.
 *
 * Example dwl.c adapters:
 *
 *   void
 *   view(const Arg *arg)
 *   {
 *       DwlTagViewResult res;
 *       uint32_t req = arg ? arg->ui : 0;
 *
 *       if (!selmon)
 *           return;
 *       res = req ? dwl_tag_views_select(&selmon->views, req)
 *                 : dwl_tag_views_previous(&selmon->views);
 *       if (res != DWL_TAG_VIEW_CHANGED)
 *           return;
 *       focusclient(focustop(selmon), NULL, 1);
 *       arrange(selmon);
 *       printstatus();
 *   }
 *
 *   void
 *   toggleview(const Arg *arg)
 *   {
 *       if (!selmon || !arg)
 *           return;
 *       if (dwl_tag_views_toggle(&selmon->views, arg->ui) != DWL_TAG_VIEW_CHANGED)
 *           return;
 *       focusclient(focustop(selmon), NULL, 1);
 *       arrange(selmon);
 *       printstatus();
 *   }
 */
#ifndef DWL_TAGS_H
#define DWL_TAGS_H

#include <stdbool.h>
#include <stdint.h>

enum {
	DWL_TAGS_MAX = 31,
};

typedef enum {
	DWL_TAG_VIEW_INVALID = -1,
	DWL_TAG_VIEW_UNCHANGED = 0,
	DWL_TAG_VIEW_CHANGED = 1,
} DwlTagViewResult;

typedef struct {
	uint32_t mask;      /* non-zero, normalized to tag_mask */
	uint32_t primary;   /* 0-based active tag index; 0 while all is true */
	bool all;           /* true iff tag_count > 1 && mask == tag_mask */
} DwlTagView;

typedef struct {
	uint32_t tag_count; /* 1..DWL_TAGS_MAX */
	uint32_t tag_mask;  /* (1u << tag_count) - 1u */
	DwlTagView cur;
	DwlTagView prev;
} DwlTagViews;

/* Pure mask helpers (no negative or >= 32-bit shifts) */
uint32_t dwl_tags_mask_all(uint32_t tag_count);
uint32_t dwl_tags_bit(uint32_t index);
uint32_t dwl_tags_normalize(uint32_t raw_mask, uint32_t tag_count);
bool dwl_tags_lowest_bit(uint32_t mask, uint32_t tag_count, uint32_t *out_index);

/* View state operations; DWL_TAG_VIEW_INVALID and _UNCHANGED never mutate *views */
DwlTagViewResult dwl_tag_views_init(DwlTagViews *views, uint32_t tag_count);
DwlTagViewResult dwl_tag_views_select(DwlTagViews *views, uint32_t raw_mask);
DwlTagViewResult dwl_tag_views_toggle(DwlTagViews *views, uint32_t raw_mask);
DwlTagViewResult dwl_tag_views_previous(DwlTagViews *views);

#endif /* DWL_TAGS_H */
