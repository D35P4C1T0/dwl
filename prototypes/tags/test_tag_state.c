/*
 * Table-driven and scenario tests for the standalone dwl tag state model (A0).
 * See LICENSE file for copyright and license details.
 */
#include "tag_state.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;
static int g_groups = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

#define CHECK_INVARIANTS(world, label) do { \
	char err_buf[256]; \
	g_checks++; \
	if (!dwl_world_check_invariants((world), err_buf, sizeof(err_buf))) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d] invariant (%s): %s\n", \
				__FILE__, __LINE__, (label), err_buf); \
	} \
} while (0)

static DwlTagDefaults
make_defaults(uint32_t tag_count)
{
	DwlTagDefaults d;
	d.tag_count = tag_count;
	d.layout_count = 3;
	d.layouts[0] = 0; /* tile */
	d.layouts[1] = 1; /* float */
	d.sel_layout = 0;
	d.mfact = 0.55f;
	d.nmaster = 1;
	d.gaps_enabled = 1;
	d.gap_px = 6;
	return d;
}

static bool
float_eq(float a, float b)
{
	return fabsf(a - b) < 1e-5f;
}

/* 1. Bit & mask helpers */
static void
test_mask_helpers(void)
{
	struct {
		const char *name;
		uint32_t tag_count;
		uint32_t expect_mask;
	} mask_cases[] = {
		{ "zero_invalid", 0, 0u },
		{ "one_tag", 1, 0x1u },
		{ "nine_tags", 9, 0x1FFu },
		{ "thirty_one_tags", 31, 0x7FFFFFFFu },
		{ "thirty_two_invalid", 32, 0u },
		{ "max_u32_invalid", UINT32_MAX, 0u },
	};
	struct {
		const char *name;
		uint32_t tag_index;
		uint32_t expect_bit;
	} bit_cases[] = {
		{ "bit_0", 0, 1u << 0 },
		{ "bit_8", 8, 1u << 8 },
		{ "bit_30", 30, 1u << 30 },
		{ "bit_31_oob", 31, 0u },
		{ "bit_32_oob", 32, 0u },
		{ "bit_max_oob", UINT32_MAX, 0u },
	};
	struct {
		const char *name;
		uint32_t mask;
		uint32_t tag_count;
		bool expect_ok;
		uint32_t expect_idx;
	} lowest_cases[] = {
		{ "empty_mask", 0u, 9, false, 0 },
		{ "oob_only_9", 1u << 9, 9, false, 0 },
		{ "oob_bit31_on_31", 1u << 31, 31, false, 0 },
		{ "single_tag_0", 1u << 0, 1, true, 0 },
		{ "combined_2_and_5", (1u << 2) | (1u << 5), 9, true, 2 },
		{ "top_bit_30", 1u << 30, 31, true, 30 },
		{ "top_bit_30_with_oob31", (1u << 30) | (1u << 31), 31, true, 30 },
		{ "all_31", ~0u, 31, true, 0 },
	};
	size_t i;

	g_groups++;
	for (i = 0; i < sizeof(mask_cases) / sizeof(mask_cases[0]); i++) {
		uint32_t got = dwl_tag_mask_all(mask_cases[i].tag_count);
		CHECK(got == mask_cases[i].expect_mask,
				"mask_all[%s]: got 0x%x want 0x%x",
				mask_cases[i].name, got, mask_cases[i].expect_mask);
	}
	for (i = 0; i < sizeof(bit_cases) / sizeof(bit_cases[0]); i++) {
		uint32_t got = dwl_tag_bit(bit_cases[i].tag_index);
		CHECK(got == bit_cases[i].expect_bit,
				"tag_bit[%s]: got 0x%x want 0x%x",
				bit_cases[i].name, got, bit_cases[i].expect_bit);
	}
	for (i = 0; i < sizeof(lowest_cases) / sizeof(lowest_cases[0]); i++) {
		uint32_t idx = 999;
		bool ok = dwl_tag_lowest_bit(lowest_cases[i].mask,
				lowest_cases[i].tag_count, &idx);
		CHECK(ok == lowest_cases[i].expect_ok,
				"lowest_bit[%s]: ok=%d want %d",
				lowest_cases[i].name, ok, lowest_cases[i].expect_ok);
		if (lowest_cases[i].expect_ok) {
			CHECK(idx == lowest_cases[i].expect_idx,
					"lowest_bit[%s]: idx=%u want %u",
					lowest_cases[i].name, idx, lowest_cases[i].expect_idx);
		}
	}
}

/* 2. Init validation table */
static void
test_init_validation(void)
{
	DwlOutputTags ot;
	DwlTagDefaults d;
	DwlTagStatus st;

	g_groups++;
	d = make_defaults(9);
	CHECK(dwl_output_tags_init(NULL, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"NULL ot rejected");
	CHECK(dwl_output_tags_init(&ot, 1, NULL) == DWL_TAG_ERR_INVALID_ARG,
			"NULL defaults rejected");
	CHECK(dwl_output_tags_init(&ot, DWL_TAG_OUTPUT_NONE, &d) == DWL_TAG_ERR_INVALID_ARG,
			"output_id 0 rejected");

	d = make_defaults(0);
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"tag_count 0 rejected");
	d = make_defaults(32);
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"tag_count 32 rejected");

	d = make_defaults(9);
	d.layout_count = 0;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"layout_count 0 rejected");

	d = make_defaults(9);
	d.layouts[1] = 3;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"layout index >= layout_count rejected");

	d = make_defaults(9);
	d.sel_layout = 2;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"sel_layout > 1 rejected");

	d = make_defaults(9);
	d.mfact = NAN;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"NaN mfact rejected");
	d.mfact = 0.05f;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"low mfact rejected");
	d.mfact = 0.95f;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"high mfact rejected");

	d = make_defaults(9);
	d.nmaster = -1;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"negative nmaster rejected");

	d = make_defaults(9);
	d.gap_px = -1;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_ERR_INVALID_ARG,
			"negative gap_px rejected");

	d = make_defaults(1);
	st = dwl_output_tags_init(&ot, 1, &d);
	CHECK(st == DWL_TAG_OK && ot.tag_mask == 0x1u && !ot.cur.is_all_tags
			&& ot.cur.mask == 0x1u && ot.cur.primary_tag == 0,
			"1-tag init valid");
}

enum OpKind {
	OP_VIEW,
	OP_VIEW_PREV,
	OP_VIEW_ARG,
	OP_TOGGLEVIEW,
};

typedef struct {
	const char *name;
	enum OpKind op;
	uint32_t mask;
	DwlTagStatus expect_status;
	uint32_t expect_cur_mask;
	uint32_t expect_cur_primary;
	bool expect_cur_all;
	uint32_t expect_prev_mask;
	uint32_t expect_prev_primary;
	bool expect_prev_all;
} ViewStep;

static void
run_view_table(const char *suite, uint32_t tag_count,
		const ViewStep *steps, size_t count)
{
	DwlTagDefaults d = make_defaults(tag_count);
	DwlOutputTags ot;
	size_t i;

	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_OK,
			"%s: init failed", suite);

	for (i = 0; i < count; i++) {
		DwlTagStatus st = DWL_TAG_ERR_INVALID_ARG;
		switch (steps[i].op) {
		case OP_VIEW:
			st = dwl_output_tags_view(&ot, steps[i].mask);
			break;
		case OP_VIEW_PREV:
			st = dwl_output_tags_view_previous(&ot);
			break;
		case OP_VIEW_ARG:
			st = dwl_output_tags_view_arg(&ot, steps[i].mask);
			break;
		case OP_TOGGLEVIEW:
			st = dwl_output_tags_toggleview(&ot, steps[i].mask);
			break;
		}
		CHECK(st == steps[i].expect_status,
				"%s[%s]: status=%s want %s", suite, steps[i].name,
				dwl_tag_status_str(st),
				dwl_tag_status_str(steps[i].expect_status));
		CHECK(ot.cur.mask == steps[i].expect_cur_mask
				&& ot.cur.primary_tag == steps[i].expect_cur_primary
				&& ot.cur.is_all_tags == steps[i].expect_cur_all,
				"%s[%s]: cur=(0x%x, p=%u, all=%d) want (0x%x, p=%u, all=%d)",
				suite, steps[i].name,
				ot.cur.mask, ot.cur.primary_tag, ot.cur.is_all_tags,
				steps[i].expect_cur_mask, steps[i].expect_cur_primary,
				steps[i].expect_cur_all);
		CHECK(ot.prev.mask == steps[i].expect_prev_mask
				&& ot.prev.primary_tag == steps[i].expect_prev_primary
				&& ot.prev.is_all_tags == steps[i].expect_prev_all,
				"%s[%s]: prev=(0x%x, p=%u, all=%d) want (0x%x, p=%u, all=%d)",
				suite, steps[i].name,
				ot.prev.mask, ot.prev.primary_tag, ot.prev.is_all_tags,
				steps[i].expect_prev_mask, steps[i].expect_prev_primary,
				steps[i].expect_prev_all);
	}
}

/* 3. Table-driven view/toggleview/all-tags/previous tests for 1, 9, and 31 tags */
static void
test_view_tables(void)
{
	const ViewStep steps_1tag[] = {
		{ "view_same_tag0", OP_VIEW, 1u, DWL_TAG_NO_CHANGE, 1u, 0, false, 1u, 0, false },
		{ "view_all_is_tag0", OP_VIEW, ~0u, DWL_TAG_NO_CHANGE, 1u, 0, false, 1u, 0, false },
		{ "view_empty_err", OP_VIEW, 0u, DWL_TAG_ERR_EMPTY_MASK, 1u, 0, false, 1u, 0, false },
		{ "view_oob_err", OP_VIEW, 1u << 1, DWL_TAG_ERR_EMPTY_MASK, 1u, 0, false, 1u, 0, false },
		{ "view_arg_oob_not_prev", OP_VIEW_ARG, 1u << 5, DWL_TAG_ERR_EMPTY_MASK, 1u, 0, false, 1u, 0, false },
		{ "view_prev_noop", OP_VIEW_PREV, 0u, DWL_TAG_NO_CHANGE, 1u, 0, false, 1u, 0, false },
		{ "toggleview_last_err", OP_TOGGLEVIEW, 1u, DWL_TAG_ERR_EMPTY_MASK, 1u, 0, false, 1u, 0, false },
		{ "toggleview_oob_err", OP_TOGGLEVIEW, 1u << 2, DWL_TAG_ERR_EMPTY_MASK, 1u, 0, false, 1u, 0, false },
	};

	const ViewStep steps_9tag[] = {
		/* Switch to tag 4 (bit 3) */
		{ "view_tag4", OP_VIEW, 1u << 3, DWL_TAG_OK, 1u << 3, 3, false, 1u << 0, 0, false },
		/* Repeat view_tag4 is no-op and preserves prev=tag1 */
		{ "view_tag4_repeat", OP_VIEW, 1u << 3, DWL_TAG_NO_CHANGE, 1u << 3, 3, false, 1u << 0, 0, false },
		/* Out-of-range arg does NOT act as Alt+Tab */
		{ "view_arg_oob_rejected", OP_VIEW_ARG, 1u << 9, DWL_TAG_ERR_EMPTY_MASK, 1u << 3, 3, false, 1u << 0, 0, false },
		/* Combine tag 1 into tag 4 -> primary stays 3 (tag 4) */
		{ "toggleview_add_tag1", OP_TOGGLEVIEW, 1u << 0, DWL_TAG_OK, (1u << 0) | (1u << 3), 3, false, 1u << 0, 0, false },
		/* Combine tag 6 -> primary still 3 */
		{ "toggleview_add_tag6", OP_TOGGLEVIEW, 1u << 5, DWL_TAG_OK, (1u << 0) | (1u << 3) | (1u << 5), 3, false, 1u << 0, 0, false },
		/* Switch to tag 2 -> prev preserves combined mask AND primary=3! */
		{ "view_tag2", OP_VIEW, 1u << 1, DWL_TAG_OK, 1u << 1, 1, false, (1u << 0) | (1u << 3) | (1u << 5), 3, false },
		/* Alt+Tab #1 restores combined mask AND primary=3 */
		{ "prev_toggle_1", OP_VIEW_PREV, 0u, DWL_TAG_OK, (1u << 0) | (1u << 3) | (1u << 5), 3, false, 1u << 1, 1, false },
		/* Alt+Tab #2 goes back to tag 2 */
		{ "prev_toggle_2", OP_VIEW_PREV, 0u, DWL_TAG_OK, 1u << 1, 1, false, (1u << 0) | (1u << 3) | (1u << 5), 3, false },
		/* Alt+Tab #3 via legacy Arg(0) restores combined mask + primary=3 */
		{ "prev_toggle_3_arg", OP_VIEW_ARG, 0u, DWL_TAG_OK, (1u << 0) | (1u << 3) | (1u << 5), 3, false, 1u << 1, 1, false },
		/* Turn off primary tag 4 -> primary falls back to lowest bit (0 = tag 1) */
		{ "toggleview_drop_primary", OP_TOGGLEVIEW, 1u << 3, DWL_TAG_OK, (1u << 0) | (1u << 5), 0, false, 1u << 1, 1, false },
		/* Enter all-tags via ~0u */
		{ "enter_all_tilde0", OP_VIEW, ~0u, DWL_TAG_OK, 0x1FFu, 0, true, (1u << 0) | (1u << 5), 0, false },
		/* Repeat enter all-tags via normalized TAGMASK is NO_CHANGE */
		{ "repeat_all_tagmask", OP_VIEW, 0x1FFu, DWL_TAG_NO_CHANGE, 0x1FFu, 0, true, (1u << 0) | (1u << 5), 0, false },
		/* Exit all-tags via Alt+Tab restores combined prev */
		{ "exit_all_via_prev", OP_VIEW_PREV, 0u, DWL_TAG_OK, (1u << 0) | (1u << 5), 0, false, 0x1FFu, 0, true },
		/* Re-enter all-tags via Alt+Tab */
		{ "reenter_all_via_prev", OP_VIEW_PREV, 0u, DWL_TAG_OK, 0x1FFu, 0, true, (1u << 0) | (1u << 5), 0, false },
		/* Exit all-tags by turning off tag 1 -> lowest bit becomes 1 (tag 2) */
		{ "exit_all_toggle_tag1", OP_TOGGLEVIEW, 1u << 0, DWL_TAG_OK, 0x1FEu, 1, false, (1u << 0) | (1u << 5), 0, false },
		/* Re-enter all-tags by toggling tag 1 back on -> enters all_profile! */
		{ "reenter_all_via_toggle", OP_TOGGLEVIEW, 1u << 0, DWL_TAG_OK, 0x1FFu, 0, true, (1u << 0) | (1u << 5), 0, false },
		/* Exit all-tags by turning off tag 5 -> lowest bit is 0 (tag 1) */
		{ "exit_all_toggle_tag5", OP_TOGGLEVIEW, 1u << 4, DWL_TAG_OK, 0x1EFu, 0, false, (1u << 0) | (1u << 5), 0, false },
		/* Clearing all active bits with toggleview fails with ERR_EMPTY_MASK */
		{ "toggleview_clear_all_err", OP_TOGGLEVIEW, 0x1EFu, DWL_TAG_ERR_EMPTY_MASK, 0x1EFu, 0, false, (1u << 0) | (1u << 5), 0, false },
		/* Direct view of multi-tag mask retaining primary 0 */
		{ "view_multi_retain_primary", OP_VIEW, (1u << 0) | (1u << 8), DWL_TAG_OK, (1u << 0) | (1u << 8), 0, false, 0x1EFu, 0, false },
		/* Direct view of disjoint multi-tag mask picks lowest bit (2) */
		{ "view_multi_lowest_bit", OP_VIEW, (1u << 2) | (1u << 7), DWL_TAG_OK, (1u << 2) | (1u << 7), 2, false, (1u << 0) | (1u << 8), 0, false },
	};

	const ViewStep steps_31tag[] = {
		/* Switch to tag 31 (bit 30) */
		{ "view_tag31", OP_VIEW, 1u << 30, DWL_TAG_OK, 1u << 30, 30, false, 1u << 0, 0, false },
		/* Bit 31 is out of range (31 tags use bits 0..30) */
		{ "view_bit31_oob", OP_VIEW, 1u << 31, DWL_TAG_ERR_EMPTY_MASK, 1u << 30, 30, false, 1u << 0, 0, false },
		{ "view_arg_bit31_oob", OP_VIEW_ARG, 1u << 31, DWL_TAG_ERR_EMPTY_MASK, 1u << 30, 30, false, 1u << 0, 0, false },
		/* Combine tag 1 with tag 31 -> primary remains 30 */
		{ "toggleview_add_tag1", OP_TOGGLEVIEW, 1u << 0, DWL_TAG_OK, (1u << 0) | (1u << 30), 30, false, 1u << 0, 0, false },
		/* Enter all-tags via ~0u (normalizes to 0x7FFFFFFFu) */
		{ "enter_all_31", OP_VIEW, ~0u, DWL_TAG_OK, 0x7FFFFFFFu, 0, true, (1u << 0) | (1u << 30), 30, false },
		/* Exit all-tags via toggleview dropping bit 0 -> lowest is 1 */
		{ "exit_all_31_drop_0", OP_TOGGLEVIEW, 1u << 0, DWL_TAG_OK, 0x7FFFFFFEu, 1, false, (1u << 0) | (1u << 30), 30, false },
		/* Alt+Tab restores {tag1, tag31} with primary 30 */
		{ "prev_restores_tag31_primary", OP_VIEW_PREV, 0u, DWL_TAG_OK, (1u << 0) | (1u << 30), 30, false, 0x7FFFFFFEu, 1, false },
		/* Drop tag 31 -> primary falls back to 0 */
		{ "drop_tag31", OP_TOGGLEVIEW, 1u << 30, DWL_TAG_OK, 1u << 0, 0, false, 0x7FFFFFFEu, 1, false },
	};

	g_groups++;
	run_view_table("1tag", 1, steps_1tag, sizeof(steps_1tag) / sizeof(steps_1tag[0]));
	run_view_table("9tag", 9, steps_9tag, sizeof(steps_9tag) / sizeof(steps_9tag[0]));
	run_view_table("31tag", 31, steps_31tag, sizeof(steps_31tag) / sizeof(steps_31tag[0]));
}

/* 4. Independent per-tag settings & boundary checks */
static void
test_per_tag_settings(void)
{
	DwlTagDefaults d = make_defaults(31);
	DwlOutputTags ot;
	const DwlTagProfile *p;

	g_groups++;
	CHECK(dwl_output_tags_init(&ot, 1, &d) == DWL_TAG_OK, "init 31-tag");

	/* Mutate tag 0: layout=2 (monocle), mfact=0.70, nmaster=3, gaps=off/12 */
	CHECK(dwl_output_tags_set_layout(&ot, 2) == DWL_TAG_OK, "tag0 set layout 2");
	CHECK(dwl_output_tags_set_layout(&ot, 2) == DWL_TAG_NO_CHANGE, "tag0 repeat layout 2");
	CHECK(dwl_output_tags_set_mfact(&ot, 0.70f) == DWL_TAG_OK, "tag0 set mfact 0.70");
	CHECK(dwl_output_tags_inc_nmaster(&ot, 2) == DWL_TAG_OK, "tag0 inc nmaster +2");
	CHECK(dwl_output_tags_set_gaps(&ot, 0, 12) == DWL_TAG_OK, "tag0 set gaps");

	/* Switch to tag 30 (bit 30): must still have pristine defaults */
	CHECK(dwl_output_tags_view(&ot, 1u << 30) == DWL_TAG_OK, "view tag31");
	p = dwl_output_tags_active_profile(&ot);
	CHECK(p && p->layouts[p->sel_layout] == 0 && float_eq(p->mfact, 0.55f)
			&& p->nmaster == 1 && p->gaps_enabled == 1 && p->gap_px == 6,
			"tag31 has untouched defaults");

	/* Mutate tag 30 in a combined view {tag 1, tag 31} with primary=30 */
	CHECK(dwl_output_tags_toggleview(&ot, 1u << 0) == DWL_TAG_OK, "combine tag1+tag31");
	CHECK(ot.cur.primary_tag == 30, "primary stays 30 in combined view");
	CHECK(dwl_output_tags_adjust_mfact(&ot, -0.10f) == DWL_TAG_OK, "tag31 adjust mfact");
	CHECK(dwl_output_tags_inc_nmaster(&ot, -5) == DWL_TAG_OK, "tag31 clamp nmaster to 0");
	CHECK(dwl_output_tags_toggle_gaps(&ot) == DWL_TAG_OK, "tag31 toggle gaps off");
	CHECK(dwl_output_tags_adjust_gaps(&ot, 4) == DWL_TAG_OK, "tag31 gap_px +4 -> 10");

	/* Verify tag 0 was NOT touched by edits in combined view */
	p = dwl_output_tags_profile_for_tag(&ot, 0);
	CHECK(p && p->layouts[p->sel_layout] == 2 && float_eq(p->mfact, 0.70f)
			&& p->nmaster == 3 && p->gaps_enabled == 0 && p->gap_px == 12,
			"tag0 untouched by combined view edits on primary=30");
	p = dwl_output_tags_profile_for_tag(&ot, 30);
	CHECK(p && float_eq(p->mfact, 0.45f) && p->nmaster == 0
			&& p->gaps_enabled == 0 && p->gap_px == 10,
			"tag31 updated in combined view");

	/* Enter all-tags and mutate all_profile independently */
	CHECK(dwl_output_tags_view(&ot, ~0u) == DWL_TAG_OK, "enter all-tags");
	p = dwl_output_tags_active_profile(&ot);
	CHECK(p == &ot.all_profile && p->layouts[p->sel_layout] == 0
			&& float_eq(p->mfact, 0.55f),
			"all_profile starts with defaults");
	CHECK(dwl_output_tags_set_layout(&ot, 1) == DWL_TAG_OK, "all_profile set float");
	CHECK(dwl_output_tags_set_mfact(&ot, 0.80f) == DWL_TAG_OK, "all_profile mfact 0.80");
	/* Toggle layout on all_profile back to 0, then back to 1 */
	CHECK(dwl_output_tags_toggle_layout(&ot) == DWL_TAG_OK, "all_profile toggle -> 0");
	CHECK(ot.all_profile.layouts[ot.all_profile.sel_layout] == 0, "all_profile now 0");
	CHECK(dwl_output_tags_toggle_layout(&ot) == DWL_TAG_OK, "all_profile toggle -> 1");
	CHECK(ot.all_profile.layouts[ot.all_profile.sel_layout] == 1, "all_profile now 1");

	/* Return to tag 0 and verify tag 0 retained its layout pair (2 and 0) */
	CHECK(dwl_output_tags_view(&ot, 1u << 0) == DWL_TAG_OK, "return to tag0");
	p = dwl_output_tags_active_profile(&ot);
	CHECK(p && p->layouts[p->sel_layout] == 2 && float_eq(p->mfact, 0.70f)
			&& p->nmaster == 3,
			"tag0 retained independent settings after all-tags");
	if (!p)
		return;
	CHECK(dwl_output_tags_toggle_layout(&ot) == DWL_TAG_OK, "tag0 toggle layout -> 0");
	CHECK(p->layouts[p->sel_layout] == 0, "tag0 toggled to previous layout 0");

	/* Boundary & invalid input checks (must not trigger UBSan or corrupt state) */
	CHECK(dwl_output_tags_set_layout(&ot, 3) == DWL_TAG_ERR_INVALID_ARG,
			"layout_id == layout_count rejected");
	CHECK(dwl_output_tags_set_mfact(&ot, NAN) == DWL_TAG_ERR_INVALID_ARG,
			"NaN mfact rejected");
	CHECK(dwl_output_tags_set_mfact(&ot, 0.09f) == DWL_TAG_ERR_INVALID_ARG,
			"mfact < 0.1 rejected");
	CHECK(dwl_output_tags_set_mfact(&ot, 0.91f) == DWL_TAG_ERR_INVALID_ARG,
			"mfact > 0.9 rejected");
	CHECK(dwl_output_tags_adjust_mfact(&ot, NAN) == DWL_TAG_ERR_INVALID_ARG,
			"NaN delta rejected");
	CHECK(dwl_output_tags_adjust_mfact(&ot, 0.50f) == DWL_TAG_ERR_INVALID_ARG,
			"overflowing mfact delta rejected");
	CHECK(dwl_output_tags_set_gaps(&ot, 1, -1) == DWL_TAG_ERR_INVALID_ARG,
			"negative gap_px rejected");
	CHECK(dwl_output_tags_inc_nmaster(&ot, INT_MAX) == DWL_TAG_OK
			&& p->nmaster == INT_MAX,
			"nmaster INT_MAX saturates without UB");
	CHECK(dwl_output_tags_inc_nmaster(&ot, INT_MAX) == DWL_TAG_NO_CHANGE
			&& p->nmaster == INT_MAX,
			"nmaster saturated no-op");
	CHECK(dwl_output_tags_inc_nmaster(&ot, INT_MIN) == DWL_TAG_OK
			&& p->nmaster == 0,
			"nmaster INT_MIN clamps to 0 without UB");
	CHECK(dwl_output_tags_adjust_gaps(&ot, INT_MAX) == DWL_TAG_OK
			&& p->gap_px == INT_MAX,
			"gap_px INT_MAX saturates without UB");
	CHECK(dwl_output_tags_adjust_gaps(&ot, INT_MIN) == DWL_TAG_OK
			&& p->gap_px == 0,
			"gap_px INT_MIN clamps to 0 without UB");
}

/* 5. Two outputs, disappearing focused clients, multi-tag single render, fullscreen, closemon */
static void
test_two_outputs_and_lifecycle(void)
{
	DwlTagWorld w;
	DwlTagDefaults d9 = make_defaults(9);
	DwlTagDefaults d31 = make_defaults(31);
	DwlOutputTags *out1;
	DwlOutputTags *out2;
	DwlClientId vis[DWL_WORLD_MAX_CLIENTS];
	size_t nvis;

	g_groups++;
	dwl_world_init(&w);
	CHECK(dwl_world_add_output(&w, 1, &d9) == DWL_TAG_OK, "add output 1 (9 tags)");
	CHECK(dwl_world_add_output(&w, 2, &d31) == DWL_TAG_OK, "add output 2 (31 tags)");
	CHECK(w.selected_output == 1, "output 1 initially selected");
	CHECK_INVARIANTS(&w, "two outputs init");

	/* Map C10 and C11 on output 1, tag 1; C12 on output 1, tag 2 */
	CHECK(dwl_world_map_client(&w, 10, 1, 1u << 0, 0, false, false) == DWL_TAG_OK, "map C10");
	CHECK(dwl_world_map_client(&w, 11, 1, 1u << 0, 0, false, false) == DWL_TAG_OK, "map C11");
	CHECK(w.focused_client == 11, "newly mapped C11 focused on tag 1");
	CHECK(dwl_world_focus_client(&w, 10) == DWL_TAG_OK, "focus C10 on tag 1");
	CHECK(w.focused_client == 10, "C10 focused");

	/* Map C12 on hidden tag 2 -> must NOT steal focus from tag 1 */
	CHECK(dwl_world_map_client(&w, 12, 1, 1u << 1, 0, false, false) == DWL_TAG_OK, "map C12 hidden");
	CHECK(w.focused_client == 10, "hidden C12 did not steal focus");

	/* Map C20 on output 2, tag 31 (bit 30) */
	CHECK(dwl_world_view(&w, 2, 1u << 30) == DWL_TAG_OK, "output 2 view tag 31");
	CHECK(dwl_world_map_client(&w, 20, 2, 1u << 30, 0, false, false) == DWL_TAG_OK, "map C20 on out2 tag31");

	/* Change output 2 tag 31 layout & mfact; output 1 tag 1 must remain unaffected */
	out1 = dwl_world_get_output_mut(&w, 1);
	out2 = dwl_world_get_output_mut(&w, 2);
	CHECK(dwl_output_tags_set_layout(out2, 2) == DWL_TAG_OK, "out2 tag31 monocle");
	CHECK(dwl_output_tags_set_mfact(out2, 0.75f) == DWL_TAG_OK, "out2 tag31 mfact 0.75");
	CHECK(dwl_output_tags_active_profile(out1)->layouts[0] == 0
			&& float_eq(dwl_output_tags_active_profile(out1)->mfact, 0.55f),
			"out1 isolated from out2");

	/* PLAN.md M1 exit test: switch out1 to tag 2, close C10 while hidden on tag 1, return to tag 1 */
	CHECK(dwl_world_view(&w, 1, 1u << 1) == DWL_TAG_OK, "out1 switch to tag 2");
	CHECK(w.focused_client == 12, "tag 2 focuses C12");
	CHECK(dwl_world_unmap_client(&w, 10) == DWL_TAG_OK, "unmap hidden C10");
	CHECK(w.focused_client == 12, "tag 2 still focused on C12 after hidden unmap");
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "out1 return to tag 1");
	CHECK(w.focused_client == 11, "tag 1 focus resolves cleanly to live client C11");
	CHECK(dwl_output_tags_profile_for_tag(out1, 0)->last_focus == 11,
			"tag 1 last_focus updated to C11");
	CHECK_INVARIANTS(&w, "hidden client unmap recovery");

	/* Disappearing focused client while visible: unmap C11 -> tag 1 now empty -> focus 0 */
	CHECK(dwl_world_unmap_client(&w, 11) == DWL_TAG_OK, "unmap visible C11");
	CHECK(w.focused_client == DWL_TAG_CLIENT_NONE, "empty tag 1 has no focus");
	CHECK_INVARIANTS(&w, "visible last client unmap");

	/* Multi-tag client single-render + independent per-tag focus memory */
	CHECK(dwl_world_map_client(&w, 13, 1, (1u << 0) | (1u << 1), 0, false, false) == DWL_TAG_OK,
			"map multi-tag C13 on tags 1+2");
	CHECK(dwl_world_map_client(&w, 14, 1, 1u << 0, 0, false, false) == DWL_TAG_OK,
			"map C14 on tag 1");
	/* On tag 1, C14 is focused; switch to tag 2 and focus C13; return to tag 1 -> C14 restored! */
	CHECK(w.focused_client == 14, "tag 1 focused on C14");
	CHECK(dwl_world_view(&w, 1, 1u << 1) == DWL_TAG_OK, "switch to tag 2");
	CHECK(dwl_world_focus_client(&w, 13) == DWL_TAG_OK, "focus multi-tag C13 on tag 2");
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "return to tag 1");
	CHECK(w.focused_client == 14, "tag 1 remembers C14 despite C13 focused on tag 2");

	/* Combined view {tag 1, tag 2} renders multi-tag C13 exactly once */
	CHECK(dwl_world_toggleview(&w, 1, 1u << 1) == DWL_TAG_OK, "combined view tag1+tag2");
	nvis = dwl_world_collect_visible(&w, 1, vis, DWL_WORLD_MAX_CLIENTS);
	/* Visible on out1 tags 1+2: C14, C13, C12 (newest first in tiling_order) */
	CHECK(nvis == 3 && vis[0] == 14 && vis[1] == 13 && vis[2] == 12,
			"multi-tag C13 appears exactly once in tiling order (n=%zu)", nvis);
	/* All-tags also renders C13 exactly once */
	CHECK(dwl_world_view(&w, 1, ~0u) == DWL_TAG_OK, "out1 all-tags");
	nvis = dwl_world_collect_visible(&w, 1, vis, DWL_WORLD_MAX_CLIENTS);
	CHECK(nvis == 3 && vis[0] == 14 && vis[1] == 13 && vis[2] == 12,
			"all-tags renders multi-tag C13 exactly once");

	/* Retagging and toggletag validation */
	CHECK(dwl_world_tag_client(&w, 14, 0u) == DWL_TAG_ERR_EMPTY_MASK, "tag(0) rejected");
	CHECK(dwl_world_tag_client(&w, 14, 1u << 9) == DWL_TAG_ERR_EMPTY_MASK, "tag(oob) rejected");
	CHECK(dwl_world_toggletag_client(&w, 14, 1u << 0) == DWL_TAG_ERR_EMPTY_MASK,
			"toggletag removing last bit rejected");
	CHECK(dwl_world_toggletag_client(&w, 14, 1u << 2) == DWL_TAG_OK, "toggletag add tag 3");
	CHECK(dwl_world_get_client(&w, 14)->tags == ((1u << 0) | (1u << 2)), "C14 has tags 1+3");

	/* Retag C14 off tag 1 while viewing tag 1 -> focus moves to C13 */
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "out1 view tag 1");
	CHECK(dwl_world_focus_client(&w, 14) == DWL_TAG_OK, "focus C14");
	CHECK(dwl_world_tag_client(&w, 14, 1u << 2) == DWL_TAG_OK, "retag C14 to tag 3");
	CHECK(w.focused_client == 13, "focus moved to C13 after C14 retagged away");
	CHECK_INVARIANTS(&w, "retag away focus update");

	/* Fullscreen + transient child precedence */
	CHECK(dwl_world_map_client(&w, 15, 1, 1u << 0, 0, false, true) == DWL_TAG_OK,
			"map fullscreen C15 on tag 1");
	CHECK(w.focused_client == 15, "fullscreen C15 takes focus");
	CHECK(dwl_world_focus_client(&w, 13) == DWL_TAG_ERR_INVALID_ARG,
			"non-child C13 cannot steal focus from fullscreen C15");
	CHECK(dwl_world_map_client(&w, 16, 1, 1u << 0, 15, true, false) == DWL_TAG_OK,
			"map transient dialog C16 for C15");
	CHECK(w.focused_client == 16, "transient child C16 can be focused above fullscreen C15");
	CHECK(dwl_world_unmap_client(&w, 16) == DWL_TAG_OK, "unmap dialog C16");
	CHECK(w.focused_client == 15, "focus returns to fullscreen C15");
	CHECK(dwl_world_unmap_client(&w, 15) == DWL_TAG_OK, "unmap fullscreen C15");
	CHECK(w.focused_client == 13, "focus returns to C13 after fullscreen closes");
	CHECK_INVARIANTS(&w, "fullscreen precedence");

	/* Move client C13 from output 1 to output 2 adopting output 2's active tag (tag 31) */
	CHECK(dwl_world_move_client_output(&w, 13, 2, 0u) == DWL_TAG_OK, "move C13 -> out2");
	CHECK(dwl_world_get_client(&w, 13)->output_id == 2
			&& dwl_world_get_client(&w, 13)->tags == (1u << 30),
			"C13 adopted out2 active tag 31");
	CHECK(w.focused_client == DWL_TAG_CLIENT_NONE, "out1 tag 1 now empty after C13 moved");
	CHECK(dwl_world_select_output(&w, 2) == DWL_TAG_OK, "select out2");
	CHECK(w.focused_client == 20, "out2 kept its remembered focus C20");
	CHECK_INVARIANTS(&w, "move client across outputs");

	/* Remove output 2 (currently selected, 31 tags) -> migrates C20 & C13 (on bit 30!) to output 1 (9 tags) */
	CHECK(dwl_world_remove_output(&w, 2) == DWL_TAG_OK, "remove output 2");
	CHECK(w.selected_output == 1, "selected_output fell back to output 1");
	/* Bit 30 is outside output 1's 9-tag mask, so C20 & C13 fall back to out1's cur.mask (tag 1)! */
	CHECK(dwl_world_get_client(&w, 20)->output_id == 1
			&& dwl_world_get_client(&w, 20)->tags == (1u << 0),
			"C20 migrated to out1 with safe fallback mask");
	CHECK(dwl_world_get_client(&w, 13)->output_id == 1
			&& dwl_world_get_client(&w, 13)->tags == (1u << 0),
			"C13 migrated to out1 with safe fallback mask");
	CHECK(w.focused_client == 20 || w.focused_client == 13,
			"focus resolved to live migrated client on out1");
	CHECK_INVARIANTS(&w, "remove output with heterogeneous tag_count fallback");

	/* Remove last remaining output 1 -> clients detach preserving tags, focus clears */
	CHECK(dwl_world_remove_output(&w, 1) == DWL_TAG_OK, "remove last output 1");
	CHECK(w.selected_output == DWL_TAG_OUTPUT_NONE
			&& w.focused_client == DWL_TAG_CLIENT_NONE,
			"no outputs -> no selected output or focus");
	CHECK(dwl_world_get_client(&w, 14)->output_id == DWL_TAG_OUTPUT_NONE
			&& dwl_world_get_client(&w, 14)->tags == (1u << 2),
			"detached C14 preserved tag 3");
	CHECK_INVARIANTS(&w, "all outputs removed");

	/* Reattach a new 1-tag output 3 -> detached clients reattach safely on tag 0 */
	{
		DwlTagDefaults d1 = make_defaults(1);
		CHECK(dwl_world_add_output(&w, 3, &d1) == DWL_TAG_OK, "add 1-tag output 3");
		CHECK(w.selected_output == 3, "output 3 selected");
		CHECK(dwl_world_get_client(&w, 14)->output_id == 3
				&& dwl_world_get_client(&w, 14)->tags == 1u,
				"C14 reattached to 1-tag output with valid mask 1u");
		CHECK(w.focused_client != DWL_TAG_CLIENT_NONE, "focus restored on reattach");
		CHECK_INVARIANTS(&w, "reattach to 1-tag output");
	}
}

/* 6. Seeded deterministic state-machine fuzz checking all invariants every step */
static uint32_t
xorshift32(uint32_t *state)
{
	uint32_t x = *state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	*state = x;
	return x;
}

static void
test_seeded_invariants(void)
{
	DwlTagWorld w;
	DwlTagDefaults d9 = make_defaults(9);
	DwlTagDefaults d31 = make_defaults(31);
	uint32_t rng = 0xA05EA123u;
	DwlClientId next_cid = 100;
	int step;

	g_groups++;
	dwl_world_init(&w);
	CHECK(dwl_world_add_output(&w, 1, &d9) == DWL_TAG_OK, "fuzz add out1");
	CHECK(dwl_world_add_output(&w, 2, &d31) == DWL_TAG_OK, "fuzz add out2");

	for (step = 0; step < 500; step++) {
		uint32_t r = xorshift32(&rng);
		DwlOutputId oid = (r & 1u) ? 1 : 2;
		uint32_t op = (r >> 1) % 10u;
		uint32_t mask = xorshift32(&rng);

		switch (op) {
		case 0: /* map client */
			if (w.tiling_count < 24) {
				uint32_t tags = (mask % 5u == 0) ? 0u : mask;
				dwl_world_map_client(&w, next_cid++, oid, tags, 0,
						(mask & 8u) != 0, false);
			}
			break;
		case 1: /* unmap a live client */
			if (w.tiling_count > 0) {
				size_t idx = mask % w.tiling_count;
				dwl_world_unmap_client(&w, w.tiling_order[idx]);
			}
			break;
		case 2: /* view */
			dwl_world_view(&w, oid, (mask % 7u == 0) ? ~0u : mask);
			break;
		case 3: /* view_previous */
			dwl_world_view_previous(&w, oid);
			break;
		case 4: /* toggleview */
			dwl_world_toggleview(&w, oid, mask);
			break;
		case 5: /* tag a live client */
			if (w.tiling_count > 0) {
				size_t idx = mask % w.tiling_count;
				dwl_world_tag_client(&w, w.tiling_order[idx], mask);
			}
			break;
		case 6: /* toggletag a live client */
			if (w.tiling_count > 0) {
				size_t idx = mask % w.tiling_count;
				dwl_world_toggletag_client(&w, w.tiling_order[idx], mask);
			}
			break;
		case 7: /* move client between outputs */
			if (w.tiling_count > 0) {
				size_t idx = mask % w.tiling_count;
				dwl_world_move_client_output(&w, w.tiling_order[idx], oid,
						(mask & 1u) ? 0u : mask);
			}
			break;
		case 8: /* select output + mutate active profile */
			dwl_world_select_output(&w, oid);
			{
				DwlOutputTags *ot = dwl_world_get_output_mut(&w, oid);
				if (ot) {
					dwl_output_tags_set_layout(ot, mask % 4u);
					dwl_output_tags_inc_nmaster(ot, (int)(mask % 5u) - 2);
					dwl_output_tags_adjust_gaps(ot, (int)(mask % 7u) - 3);
				}
			}
			break;
		case 9: /* focus a visible client */
			{
				DwlClientId vis[DWL_WORLD_MAX_CLIENTS];
				size_t n = dwl_world_collect_visible(&w, oid, vis,
						DWL_WORLD_MAX_CLIENTS);
				if (n > 0)
					dwl_world_focus_client(&w, vis[mask % n]);
			}
			break;
		}
		CHECK_INVARIANTS(&w, "seeded fuzz step");
	}
}

/* 7. Explicit error paths, hidden-tag move/retag, combined-view focus fallback, tiling invariance */
static void
test_edge_and_error_cases(void)
{
	DwlTagWorld w;
	DwlTagDefaults d9 = make_defaults(9);
	DwlTagDefaults d31 = make_defaults(31);
	DwlOutputTags ot;
	DwlClientId saved_tiling[DWL_WORLD_MAX_CLIENTS];
	size_t saved_n;

	g_groups++;

	/* NULL pointer & invalid handle checks */
	CHECK(dwl_output_tags_active_profile(NULL) == NULL, "NULL active_profile");
	CHECK(dwl_output_tags_profile_for_tag(NULL, 0) == NULL, "NULL profile_for_tag");
	CHECK(dwl_output_tags_view(NULL, 1u) == DWL_TAG_ERR_INVALID_ARG, "NULL view");
	CHECK(dwl_output_tags_view_previous(NULL) == DWL_TAG_ERR_INVALID_ARG, "NULL view_prev");
	CHECK(dwl_output_tags_view_arg(NULL, 0u) == DWL_TAG_ERR_INVALID_ARG, "NULL view_arg");
	CHECK(dwl_output_tags_toggleview(NULL, 1u) == DWL_TAG_ERR_INVALID_ARG, "NULL toggleview");
	CHECK(dwl_output_tags_set_layout(NULL, 0) == DWL_TAG_ERR_INVALID_ARG, "NULL set_layout");
	CHECK(dwl_output_tags_toggle_layout(NULL) == DWL_TAG_ERR_INVALID_ARG, "NULL toggle_layout");
	CHECK(dwl_output_tags_set_mfact(NULL, 0.5f) == DWL_TAG_ERR_INVALID_ARG, "NULL set_mfact");
	CHECK(dwl_output_tags_adjust_mfact(NULL, 0.1f) == DWL_TAG_ERR_INVALID_ARG, "NULL adjust_mfact");
	CHECK(dwl_output_tags_inc_nmaster(NULL, 1) == DWL_TAG_ERR_INVALID_ARG, "NULL inc_nmaster");
	CHECK(dwl_output_tags_set_gaps(NULL, 1, 4) == DWL_TAG_ERR_INVALID_ARG, "NULL set_gaps");
	CHECK(dwl_output_tags_toggle_gaps(NULL) == DWL_TAG_ERR_INVALID_ARG, "NULL toggle_gaps");
	CHECK(dwl_output_tags_adjust_gaps(NULL, 2) == DWL_TAG_ERR_INVALID_ARG, "NULL adjust_gaps");

	/* Same mask, different primary_tag Alt+Tab swap */
	CHECK(dwl_output_tags_init(&ot, 1, &d9) == DWL_TAG_OK, "init 9-tag");
	CHECK(dwl_output_tags_view(&ot, (1u << 0) | (1u << 3)) == DWL_TAG_OK, "view 1+4 (p=0)");
	CHECK(dwl_output_tags_view(&ot, 1u << 3) == DWL_TAG_OK, "view 4 (prev={1+4,p=0})");
	CHECK(dwl_output_tags_toggleview(&ot, 1u << 0) == DWL_TAG_OK, "toggleview 1 -> cur={1+4,p=3}");
	CHECK(ot.cur.mask == ot.prev.mask && ot.cur.primary_tag == 3 && ot.prev.primary_tag == 0,
			"same mask, distinct primary_tag");
	CHECK(dwl_output_tags_view_previous(&ot) == DWL_TAG_OK
			&& ot.cur.primary_tag == 0 && ot.prev.primary_tag == 3,
			"Alt+Tab swaps distinct primary_tag even when masks match");

	/* 31-tag all-tags entry via toggleview */
	CHECK(dwl_output_tags_init(&ot, 1, &d31) == DWL_TAG_OK, "init 31-tag");
	CHECK(dwl_output_tags_view(&ot, 0x7FFFFFFEu) == DWL_TAG_OK && !ot.cur.is_all_tags
			&& ot.cur.primary_tag == 1,
			"31-tag view 30 bits -> not all-tags, primary=1");
	CHECK(dwl_output_tags_toggleview(&ot, 1u << 0) == DWL_TAG_OK && ot.cur.is_all_tags
			&& ot.cur.mask == 0x7FFFFFFFu,
			"31-tag toggleview completes all-tags profile");

	/* World error paths, duplicate IDs, hidden-tag move/retag, combined-view focus fallback */
	dwl_world_init(&w);
	CHECK(dwl_world_add_output(&w, 1, &d9) == DWL_TAG_OK, "add out1");
	CHECK(dwl_world_add_output(&w, 1, &d9) == DWL_TAG_ERR_CAPACITY, "duplicate output rejected");
	CHECK(dwl_world_add_output(&w, 2, &d9) == DWL_TAG_OK, "add out2 (same 9 tags)");
	CHECK(dwl_world_remove_output(&w, 99) == DWL_TAG_ERR_NOT_FOUND, "missing output remove");
	CHECK(dwl_world_select_output(&w, 99) == DWL_TAG_ERR_NOT_FOUND, "missing output select");

	CHECK(dwl_world_map_client(&w, 100, 1, 1u << 0, 0, false, false) == DWL_TAG_OK, "map C100 tag1");
	CHECK(dwl_world_map_client(&w, 100, 1, 1u << 0, 0, false, false) == DWL_TAG_ERR_CAPACITY,
			"duplicate client rejected");
	CHECK(dwl_world_map_client(&w, 101, 1, 1u << 9, 0, false, false) == DWL_TAG_ERR_EMPTY_MASK,
			"oob-only map tags rejected");
	CHECK(dwl_world_map_client(&w, 101, 1, 1u << 0, 0, false, false) == DWL_TAG_OK, "map C101 tag1");
	CHECK(dwl_world_map_client(&w, 102, 1, 1u << 1, 0, false, false) == DWL_TAG_OK, "map C102 tag2");
	CHECK(dwl_world_unmap_client(&w, 999) == DWL_TAG_ERR_NOT_FOUND, "missing client unmap");
	CHECK(dwl_world_focus_client(&w, 102) == DWL_TAG_ERR_INVALID_ARG, "cannot focus hidden C102");

	/* Save tiling_order and verify focus + tag switches never reorder tiling_order */
	saved_n = w.tiling_count;
	memcpy(saved_tiling, w.tiling_order, saved_n * sizeof(saved_tiling[0]));

	/* Combined view {tag1, tag2} with primary=tag1: focus C102 (only on tag2), then view tag1 alone */
	CHECK(dwl_world_toggleview(&w, 1, 1u << 1) == DWL_TAG_OK, "combine tag1+tag2");
	CHECK(dwl_world_focus_client(&w, 102) == DWL_TAG_OK, "focus C102 in combined view");
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "return to tag1 alone");
	CHECK(w.focused_client == 101, "stale tag2 last_focus falls back to live tag1 client C101");

	/* Hidden focused client moved to output 2 while viewing tag 2 */
	CHECK(dwl_world_view(&w, 1, 1u << 1) == DWL_TAG_OK, "switch out1 -> tag2");
	CHECK(dwl_world_move_client_output(&w, 101, 2, 1u << 4) == DWL_TAG_OK,
			"move hidden C101 -> out2 tag5");
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "return out1 -> tag1");
	CHECK(w.focused_client == 100, "tag1 resolves to surviving C100 after hidden C101 moved");

	/* Hidden focused client retagged away while viewing tag 2 */
	CHECK(dwl_world_view(&w, 1, 1u << 1) == DWL_TAG_OK, "switch out1 -> tag2");
	CHECK(dwl_world_tag_client(&w, 100, 1u << 2) == DWL_TAG_OK, "retag hidden C100 -> tag3");
	CHECK(dwl_world_view(&w, 1, 1u << 0) == DWL_TAG_OK, "return out1 -> tag1 (now empty)");
	CHECK(w.focused_client == DWL_TAG_CLIENT_NONE, "tag1 empty after hidden C100 retagged");

	/* Verify tiling_order remained strictly invariant throughout focus & view changes */
	CHECK(w.tiling_count == saved_n
			&& memcmp(saved_tiling, w.tiling_order, saved_n * sizeof(saved_tiling[0])) == 0,
			"tiling_order unchanged by view/focus/retag/move");

	/* Homogeneous 9-tag monitor removal preserves client tags verbatim (tag 5 -> tag 5) */
	CHECK(dwl_world_remove_output(&w, 2) == DWL_TAG_OK, "remove out2 (9 tags)");
	CHECK(dwl_world_get_client(&w, 101)->output_id == 1
			&& dwl_world_get_client(&w, 101)->tags == (1u << 4),
			"homogeneous closemon preserves C101 tag 5 verbatim");
	CHECK_INVARIANTS(&w, "edge and error cases end");
}

int
main(void)
{
	test_mask_helpers();
	test_init_validation();
	test_view_tables();
	test_per_tag_settings();
	test_two_outputs_and_lifecycle();
	test_seeded_invariants();
	test_edge_and_error_cases();

	printf("tag_state tests: %d groups, %d checks, %d failures\n",
			g_groups, g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
