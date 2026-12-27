/*
 * Pure C horizontal column planning for ordinary and centered master (A1c).
 * See LICENSE file for copyright and license details.
 */
#include "columns.h"
#include "master.h"

#include <math.h>
#include <stdint.h>

static int
clamp_master_width(int avail, int count, int masters, float mfact,
		int cols, int min_width)
{
	int mw;
	int floor_w;
	int max_mw;

	if (mfact <= 0.0f)
		mw = 0;
	else if (mfact >= 1.0f)
		mw = avail;
	else
		mw = master_width(avail, count, masters, mfact);

	if ((int64_t)avail >= (int64_t)cols * (int64_t)min_width)
		floor_w = min_width;
	else if (min_width > 0 && avail >= cols)
		floor_w = 1;
	else
		floor_w = 0;

	max_mw = avail - (cols - 1) * floor_w;
	if (mw < floor_w)
		mw = floor_w;
	if (mw > max_mw)
		mw = max_mw;
	return mw;
}

bool
dwl_columns_plan(DwlColumnsPlan *plan, int width, int count, int nmaster,
		float mfact, int inner_gap, int min_width, bool centered)
{
	int masters;
	int slaves;
	int xgap;
	int avail;
	int mw;

	if (!plan)
		return false;
	*plan = (DwlColumnsPlan){0};

	if (width <= 0 || count <= 0 || min_width < 0
			|| isnan(mfact) || mfact < 0.0f || mfact > 1.0f)
		return false;

	masters = nmaster <= 0 ? 0 : (nmaster > count ? count : nmaster);
	slaves = count - masters;
	plan->total = count;
	plan->masters = masters;

	/* Zero masters or all masters: single column */
	if (masters == 0 || slaves == 0) {
		plan->count = 1;
		plan->cols[0].x = 0;
		plan->cols[0].width = width;
		plan->cols[0].count = count;
		return true;
	}

	/* Ordinary two-column or centered fallback with a single slave */
	if (!centered || slaves == 1) {
		xgap = tile_gap(width, 2, min_width, inner_gap, 0);
		avail = width - xgap;
		mw = clamp_master_width(avail, count, masters, mfact, 2, min_width);

		plan->count = 2;
		plan->gap = xgap;
		plan->cols[0].x = 0;
		plan->cols[0].width = mw;
		plan->cols[0].count = masters;
		plan->cols[1].x = mw + xgap;
		plan->cols[1].width = avail - mw;
		plan->cols[1].count = slaves;
		return true;
	}

	/* Centered master: 3 columns [0=left, 1=center(master), 2=right] */
	{
		int side;
		int lw;
		int rw;

		xgap = tile_gap(width, 3, min_width, inner_gap, 0);
		avail = width - 2 * xgap;
		mw = clamp_master_width(avail, count, masters, mfact, 3, min_width);
		side = avail - mw;
		lw = side / 2;
		rw = side - lw;

		plan->count = 3;
		plan->gap = xgap;
		plan->centered = true;
		plan->cols[0].x = 0;
		plan->cols[0].width = lw;
		plan->cols[0].count = slaves / 2;
		plan->cols[1].x = lw + xgap;
		plan->cols[1].width = mw;
		plan->cols[1].count = masters;
		plan->cols[2].x = lw + xgap + mw + xgap;
		plan->cols[2].width = rw;
		plan->cols[2].count = (slaves + 1) / 2;
		return true;
	}
}

int
dwl_columns_for_index(const DwlColumnsPlan *plan, int index)
{
	if (!plan || plan->count <= 0 || index < 0 || index >= plan->total)
		return -1;
	if (plan->count == 1)
		return 0;
	if (plan->count == 2)
		return index < plan->masters ? 0 : 1;
	if (index < plan->masters)
		return 1;
	return ((index - plan->masters) % 2 == 0) ? 2 : 0;
}
