/*
 * Pure C horizontal column planning for ordinary and centered master (A1c).
 * See LICENSE file for copyright and license details.
 *
 * Caller supplies already outer-inset width and handles vertical geometry.
 * Reuses master_width() and tile_gap() from src/layouts/master.c.
 *
 * Example usage in a tile / centeredmaster layout loop:
 *
 *   DwlColumnsPlan plan;
 *   int used[DWL_COLUMNS_MAX] = {0}, seen[DWL_COLUMNS_MAX] = {0}, i = 0;
 *
 *   if (!dwl_columns_plan(&plan, area.width, n, p->nmaster, p->mfact,
 *           inner, minimum, centered))
 *       return;
 *   wl_list_for_each(c, &clients, link) {
 *       int col, rem, height;
 *       if (!VISIBLEON(c, m) || c->isfloating || c->isfullscreen)
 *           continue;
 *       col = dwl_columns_for_index(&plan, i++);
 *       rem = plan.cols[col].count - seen[col]++;
 *       height = (area.height - used[col] - (rem - 1) * ygap) / rem;
 *       resize(c, (struct wlr_box){
 *           .x = area.x + plan.cols[col].x,
 *           .y = area.y + used[col],
 *           .width = plan.cols[col].width,
 *           .height = height,
 *       }, 0);
 *       used[col] += c->geom.height + ygap;
 *   }
 */
#ifndef DWL_LAYOUTS_COLUMNS_H
#define DWL_LAYOUTS_COLUMNS_H

#include <stdbool.h>

enum {
	DWL_COLUMNS_MAX = 3,
};

typedef struct {
	int x;      /* offset relative to outer-inset area.x */
	int width;  /* column width in pixels (>= 0) */
	int count;  /* number of clients assigned to this column (>= 0) */
} DwlColumn;

typedef struct {
	int count;      /* active columns: 0 (invalid), 1, 2, or 3 */
	int total;      /* total tiled clients */
	int masters;    /* clamped master count in [0, total] */
	int gap;        /* effective horizontal inner gap used */
	bool centered;  /* true iff 3-column centered mode is active */
	DwlColumn cols[DWL_COLUMNS_MAX];
} DwlColumnsPlan;

bool dwl_columns_plan(DwlColumnsPlan *plan, int width, int count, int nmaster,
		float mfact, int inner_gap, int min_width, bool centered);
int dwl_columns_for_index(const DwlColumnsPlan *plan, int index);

#endif /* DWL_LAYOUTS_COLUMNS_H */
