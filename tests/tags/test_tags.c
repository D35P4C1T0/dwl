/*
 * Standalone strict C tests for src/tags.{h,c} (A1 / D09).
 * See LICENSE file for copyright and license details.
 */
#include "tags.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_groups = 0;
static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

static bool
views_eq(const DwlTagViews *a, const DwlTagViews *b)
{
	return a->tag_count == b->tag_count
		&& a->tag_mask == b->tag_mask
		&& a->cur.mask == b->cur.mask
		&& a->cur.primary == b->cur.primary
		&& a->cur.all == b->cur.all
		&& a->prev.mask == b->prev.mask
		&& a->prev.primary == b->prev.primary
		&& a->prev.all == b->prev.all;
}

static const char *
res_str(DwlTagViewResult r)
{
	switch (r) {
	case DWL_TAG_VIEW_INVALID:
		return "INVALID";
	case DWL_TAG_VIEW_UNCHANGED:
		return "UNCHANGED";
	case DWL_TAG_VIEW_CHANGED:
		return "CHANGED";
	}
	return "UNKNOWN";
}

static void
test_mask_helpers(void)
{
	const struct {
		uint32_t count;
		uint32_t mask;
	} mask_cases[] = {
		{ 0, 0u },
		{ 1, 0x1u },
		{ 9, 0x1FFu },
		{ 31, 0x7FFFFFFFu },
		{ 32, 0u },
		{ UINT32_MAX, 0u },
	};
	const struct {
		uint32_t index;
		uint32_t bit;
	} bit_cases[] = {
		{ 0, 1u << 0 },
		{ 8, 1u << 8 },
		{ 30, 1u << 30 },
		{ 31, 0u },
		{ 32, 0u },
		{ UINT32_MAX, 0u },
	};
	const struct {
		uint32_t mask;
		uint32_t count;
		bool ok;
		uint32_t idx;
	} lowest_cases[] = {
		{ 0u, 9, false, 77 },
		{ 1u << 9, 9, false, 77 },
		{ 1u << 31, 31, false, 77 },
		{ 1u << 0, 1, true, 0 },
		{ (1u << 2) | (1u << 6), 9, true, 2 },
		{ (1u << 30) | (1u << 31), 31, true, 30 },
		{ ~0u, 31, true, 0 },
		{ 1u, 0, false, 77 },
		{ 1u, 32, false, 77 },
	};
	size_t i;

	g_groups++;
	for (i = 0; i < sizeof(mask_cases) / sizeof(mask_cases[0]); i++) {
		uint32_t got = dwl_tags_mask_all(mask_cases[i].count);
		CHECK(got == mask_cases[i].mask, "mask_all(%u)=0x%x want 0x%x",
				mask_cases[i].count, got, mask_cases[i].mask);
	}
	for (i = 0; i < sizeof(bit_cases) / sizeof(bit_cases[0]); i++) {
		uint32_t got = dwl_tags_bit(bit_cases[i].index);
		CHECK(got == bit_cases[i].bit, "bit(%u)=0x%x want 0x%x",
				bit_cases[i].index, got, bit_cases[i].bit);
	}
	CHECK(dwl_tags_normalize(~0u, 9) == 0x1FFu, "normalize ~0u for 9");
	CHECK(dwl_tags_normalize(~0u, 31) == 0x7FFFFFFFu, "normalize ~0u for 31");
	CHECK(dwl_tags_normalize(0xFFu, 0) == 0u, "normalize for count 0");
	CHECK(dwl_tags_lowest_bit(1u << 3, 9, NULL), "lowest_bit allows NULL out");

	for (i = 0; i < sizeof(lowest_cases) / sizeof(lowest_cases[0]); i++) {
		uint32_t idx = 77;
		bool ok = dwl_tags_lowest_bit(lowest_cases[i].mask,
				lowest_cases[i].count, &idx);
		CHECK(ok == lowest_cases[i].ok && idx == lowest_cases[i].idx,
				"lowest_bit(0x%x,%u)=(%d,%u) want (%d,%u)",
				lowest_cases[i].mask, lowest_cases[i].count,
				ok, idx, lowest_cases[i].ok, lowest_cases[i].idx);
	}
}

static void
test_invalid_and_immutability(void)
{
	DwlTagViews v;
	DwlTagViews before;
	DwlTagViews bad;

	g_groups++;
	CHECK(dwl_tag_views_init(NULL, 9) == DWL_TAG_VIEW_INVALID, "NULL init");
	CHECK(dwl_tag_views_select(NULL, 1u) == DWL_TAG_VIEW_INVALID, "NULL select");
	CHECK(dwl_tag_views_toggle(NULL, 1u) == DWL_TAG_VIEW_INVALID, "NULL toggle");
	CHECK(dwl_tag_views_previous(NULL) == DWL_TAG_VIEW_INVALID, "NULL previous");

	/* Invalid init must not mutate caller-owned state */
	CHECK(dwl_tag_views_init(&v, 9) == DWL_TAG_VIEW_CHANGED, "valid init 9");
	CHECK(dwl_tag_views_select(&v, 1u << 4) == DWL_TAG_VIEW_CHANGED, "select tag 5");
	before = v;
	CHECK(dwl_tag_views_init(&v, 0) == DWL_TAG_VIEW_INVALID
			&& views_eq(&v, &before),
			"init(0) invalid without mutation");
	CHECK(dwl_tag_views_init(&v, 32) == DWL_TAG_VIEW_INVALID
			&& views_eq(&v, &before),
			"init(32) invalid without mutation");
	CHECK(dwl_tag_views_init(&v, UINT32_MAX) == DWL_TAG_VIEW_INVALID
			&& views_eq(&v, &before),
			"init(UINT32_MAX) invalid without mutation");

	/* Zero-initialized and corrupted structs are rejected without mutation */
	memset(&bad, 0, sizeof(bad));
	before = bad;
	CHECK(dwl_tag_views_select(&bad, 1u) == DWL_TAG_VIEW_INVALID
			&& views_eq(&bad, &before),
			"uninit select invalid without mutation");
	CHECK(dwl_tag_views_toggle(&bad, 1u) == DWL_TAG_VIEW_INVALID
			&& views_eq(&bad, &before),
			"uninit toggle invalid without mutation");
	CHECK(dwl_tag_views_previous(&bad) == DWL_TAG_VIEW_INVALID
			&& views_eq(&bad, &before),
			"uninit previous invalid without mutation");

	/* Corrupted primary outside mask rejected without mutation */
	CHECK(dwl_tag_views_init(&bad, 9) == DWL_TAG_VIEW_CHANGED, "init corrupt test");
	bad.cur.primary = 3; /* bit 3 not set in mask 1u */
	before = bad;
	CHECK(dwl_tag_views_select(&bad, 1u << 1) == DWL_TAG_VIEW_INVALID
			&& views_eq(&bad, &before),
			"corrupt primary rejected without mutation");
}

enum Op {
	OP_SELECT,
	OP_TOGGLE,
	OP_PREV,
};

typedef struct {
	const char *name;
	enum Op op;
	uint32_t mask;
	DwlTagViewResult res;
	uint32_t cur_mask;
	uint32_t cur_primary;
	bool cur_all;
	uint32_t prev_mask;
	uint32_t prev_primary;
	bool prev_all;
} Step;

static void
run_table(const char *suite, uint32_t tag_count, const Step *steps, size_t n)
{
	DwlTagViews v;
	size_t i;

	CHECK(dwl_tag_views_init(&v, tag_count) == DWL_TAG_VIEW_CHANGED,
			"%s: init", suite);

	for (i = 0; i < n; i++) {
		DwlTagViews before = v;
		DwlTagViewResult got = DWL_TAG_VIEW_INVALID;

		switch (steps[i].op) {
		case OP_SELECT:
			got = dwl_tag_views_select(&v, steps[i].mask);
			break;
		case OP_TOGGLE:
			got = dwl_tag_views_toggle(&v, steps[i].mask);
			break;
		case OP_PREV:
			got = dwl_tag_views_previous(&v);
			break;
		}
		CHECK(got == steps[i].res, "%s[%s]: res=%s want %s",
				suite, steps[i].name, res_str(got), res_str(steps[i].res));
		if (steps[i].res != DWL_TAG_VIEW_CHANGED) {
			CHECK(views_eq(&v, &before),
					"%s[%s]: mutated on %s",
					suite, steps[i].name, res_str(steps[i].res));
		}
		CHECK(v.cur.mask == steps[i].cur_mask
				&& v.cur.primary == steps[i].cur_primary
				&& v.cur.all == steps[i].cur_all,
				"%s[%s]: cur=(0x%x,%u,%d) want (0x%x,%u,%d)",
				suite, steps[i].name,
				v.cur.mask, v.cur.primary, v.cur.all,
				steps[i].cur_mask, steps[i].cur_primary, steps[i].cur_all);
		CHECK(v.prev.mask == steps[i].prev_mask
				&& v.prev.primary == steps[i].prev_primary
				&& v.prev.all == steps[i].prev_all,
				"%s[%s]: prev=(0x%x,%u,%d) want (0x%x,%u,%d)",
				suite, steps[i].name,
				v.prev.mask, v.prev.primary, v.prev.all,
				steps[i].prev_mask, steps[i].prev_primary, steps[i].prev_all);
	}
}

static void
test_tag_count_tables(void)
{
	const Step s1[] = {
		{ "select_same", OP_SELECT, 1u, DWL_TAG_VIEW_UNCHANGED, 1u, 0, false, 1u, 0, false },
		{ "select_all_ordinary", OP_SELECT, ~0u, DWL_TAG_VIEW_UNCHANGED, 1u, 0, false, 1u, 0, false },
		{ "select_zero", OP_SELECT, 0u, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "select_oob", OP_SELECT, 1u << 1, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "select_bit31", OP_SELECT, 1u << 31, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "toggle_empty", OP_TOGGLE, 1u, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "toggle_all_empty", OP_TOGGLE, ~0u, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "toggle_oob", OP_TOGGLE, 1u << 2, DWL_TAG_VIEW_INVALID, 1u, 0, false, 1u, 0, false },
		{ "prev_noop", OP_PREV, 0u, DWL_TAG_VIEW_UNCHANGED, 1u, 0, false, 1u, 0, false },
	};

	const Step s9[] = {
		{ "select_t4", OP_SELECT, 1u << 3, DWL_TAG_VIEW_CHANGED, 1u << 3, 3, false, 1u, 0, false },
		{ "select_t4_repeat", OP_SELECT, 1u << 3, DWL_TAG_VIEW_UNCHANGED, 1u << 3, 3, false, 1u, 0, false },
		{ "select_oob_only", OP_SELECT, 0xFFFFFE00u, DWL_TAG_VIEW_INVALID, 1u << 3, 3, false, 1u, 0, false },
		{ "select_zero", OP_SELECT, 0u, DWL_TAG_VIEW_INVALID, 1u << 3, 3, false, 1u, 0, false },
		/* Toggle edits cur in place, retains primary 3, preserves prev=t1 */
		{ "toggle_add_t1", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x9u, 3, false, 1u, 0, false },
		{ "toggle_add_t6_with_oob", OP_TOGGLE, (1u << 5) | (1u << 15), DWL_TAG_VIEW_CHANGED, 0x29u, 3, false, 1u, 0, false },
		/* Explicit select saves combined cur (including primary=3) into prev */
		{ "select_t2", OP_SELECT, 1u << 1, DWL_TAG_VIEW_CHANGED, 0x2u, 1, false, 0x29u, 3, false },
		/* Repeated previous toggles restore exact mask + primary */
		{ "prev_1", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x29u, 3, false, 0x2u, 1, false },
		{ "prev_2", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x2u, 1, false, 0x29u, 3, false },
		{ "prev_3", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x29u, 3, false, 0x2u, 1, false },
		/* Dropping primary tag 4 falls back to lowest remaining bit (0) */
		{ "toggle_drop_primary", OP_TOGGLE, 1u << 3, DWL_TAG_VIEW_CHANGED, 0x21u, 0, false, 0x2u, 1, false },
		/* Enter all-tags via ~0u; repeat via 0x1FFu is UNCHANGED */
		{ "enter_all_tilde", OP_SELECT, ~0u, DWL_TAG_VIEW_CHANGED, 0x1FFu, 0, true, 0x21u, 0, false },
		{ "repeat_all_mask", OP_SELECT, 0x1FFu, DWL_TAG_VIEW_UNCHANGED, 0x1FFu, 0, true, 0x21u, 0, false },
		/* Exit all-tags via previous, then re-enter via previous */
		{ "exit_all_prev", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x21u, 0, false, 0x1FFu, 0, true },
		{ "reenter_all_prev", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x1FFu, 0, true, 0x21u, 0, false },
		/* Exit all-tags by toggle removing bit 0 -> lowest remaining is 1 */
		{ "exit_all_toggle_b0", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x1FEu, 1, false, 0x21u, 0, false },
		/* Re-enter all-tags by toggling bit 0 back on */
		{ "reenter_all_toggle", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x1FFu, 0, true, 0x21u, 0, false },
		/* Exit all-tags by toggle removing bit 4 -> lowest remaining is 0 */
		{ "exit_all_toggle_b4", OP_TOGGLE, 1u << 4, DWL_TAG_VIEW_CHANGED, 0x1EFu, 0, false, 0x21u, 0, false },
		/* Clearing all remaining bits is rejected without mutation */
		{ "toggle_clear_all", OP_TOGGLE, 0x1EFu, DWL_TAG_VIEW_INVALID, 0x1EFu, 0, false, 0x21u, 0, false },
		/* Exit all-tags via explicit multi-tag select picks lowest bit (2) */
		{ "reenter_all_sel", OP_SELECT, ~0u, DWL_TAG_VIEW_CHANGED, 0x1FFu, 0, true, 0x1EFu, 0, false },
		{ "exit_all_select_multi", OP_SELECT, (1u << 2) | (1u << 7), DWL_TAG_VIEW_CHANGED, 0x84u, 2, false, 0x1FFu, 0, true },
		/* Direct select keeping current primary 2 */
		{ "select_keep_primary", OP_SELECT, (1u << 0) | (1u << 2), DWL_TAG_VIEW_CHANGED, 0x5u, 2, false, 0x84u, 2, false },
		/* Same mask, different primary history restoration */
		{ "select_b0", OP_SELECT, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x1u, 0, false, 0x5u, 2, false },
		{ "toggle_b2_same_mask", OP_TOGGLE, 1u << 2, DWL_TAG_VIEW_CHANGED, 0x5u, 0, false, 0x5u, 2, false },
		{ "prev_swaps_primary", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, 0x5u, 2, false, 0x5u, 0, false },
	};

	const Step s31[] = {
		{ "select_t31", OP_SELECT, 1u << 30, DWL_TAG_VIEW_CHANGED, 1u << 30, 30, false, 1u, 0, false },
		{ "select_bit31_oob", OP_SELECT, 1u << 31, DWL_TAG_VIEW_INVALID, 1u << 30, 30, false, 1u, 0, false },
		{ "toggle_bit31_oob", OP_TOGGLE, 1u << 31, DWL_TAG_VIEW_INVALID, 1u << 30, 30, false, 1u, 0, false },
		{ "toggle_add_t1", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, (1u << 0) | (1u << 30), 30, false, 1u, 0, false },
		{ "enter_all_31", OP_SELECT, ~0u, DWL_TAG_VIEW_CHANGED, 0x7FFFFFFFu, 0, true, (1u << 0) | (1u << 30), 30, false },
		{ "exit_all_drop_b0", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x7FFFFFFEu, 1, false, (1u << 0) | (1u << 30), 30, false },
		{ "reenter_all_toggle_b0", OP_TOGGLE, 1u << 0, DWL_TAG_VIEW_CHANGED, 0x7FFFFFFFu, 0, true, (1u << 0) | (1u << 30), 30, false },
		{ "exit_all_prev_t31", OP_PREV, 0u, DWL_TAG_VIEW_CHANGED, (1u << 0) | (1u << 30), 30, false, 0x7FFFFFFFu, 0, true },
		{ "drop_t31_fallback_b0", OP_TOGGLE, 1u << 30, DWL_TAG_VIEW_CHANGED, 1u << 0, 0, false, 0x7FFFFFFFu, 0, true },
	};

	g_groups++;
	run_table("1tag", 1, s1, sizeof(s1) / sizeof(s1[0]));
	run_table("9tag", 9, s9, sizeof(s9) / sizeof(s9[0]));
	run_table("31tag", 31, s31, sizeof(s31) / sizeof(s31[0]));
}

static void
test_independent_outputs(void)
{
	DwlTagViews out_a;
	DwlTagViews out_b;
	DwlTagViews snap_a;
	DwlTagViews snap_b;

	g_groups++;
	CHECK(dwl_tag_views_init(&out_a, 9) == DWL_TAG_VIEW_CHANGED, "init out_a");
	CHECK(dwl_tag_views_init(&out_b, 9) == DWL_TAG_VIEW_CHANGED, "init out_b");

	snap_b = out_b;
	CHECK(dwl_tag_views_select(&out_a, 1u << 4) == DWL_TAG_VIEW_CHANGED, "out_a -> t5");
	CHECK(dwl_tag_views_toggle(&out_a, 1u << 1) == DWL_TAG_VIEW_CHANGED, "out_a +t2");
	CHECK(views_eq(&out_b, &snap_b), "out_b untouched by out_a");

	snap_a = out_a;
	CHECK(dwl_tag_views_select(&out_b, ~0u) == DWL_TAG_VIEW_CHANGED, "out_b -> all");
	CHECK(dwl_tag_views_toggle(&out_b, 1u << 0) == DWL_TAG_VIEW_CHANGED, "out_b -t1");
	CHECK(dwl_tag_views_previous(&out_b) == DWL_TAG_VIEW_CHANGED, "out_b -> prev");
	CHECK(views_eq(&out_a, &snap_a), "out_a untouched by out_b");

	CHECK(out_a.cur.mask == ((1u << 4) | (1u << 1)) && out_a.cur.primary == 4
			&& !out_a.cur.all && out_a.prev.mask == 1u,
			"out_a state intact");
	CHECK(out_b.cur.mask == 1u && out_b.cur.primary == 0
			&& !out_b.cur.all && out_b.prev.mask == 0x1FEu && out_b.prev.primary == 1,
			"out_b state intact");
}

/* Exercises the exact view()/toggleview() adapter idioms documented in src/tags.h */
static DwlTagViewResult
adapter_view(DwlTagViews *views, uint32_t arg_ui)
{
	return arg_ui ? dwl_tag_views_select(views, arg_ui)
	              : dwl_tag_views_previous(views);
}

static void
test_adapter_idiom(void)
{
	DwlTagViews v;
	DwlTagViews before;

	g_groups++;
	CHECK(dwl_tag_views_init(&v, 9) == DWL_TAG_VIEW_CHANGED, "adapter init");
	CHECK(adapter_view(&v, 1u << 2) == DWL_TAG_VIEW_CHANGED, "adapter view t3");

	/* Out-of-range arg_ui must NOT silently trigger previous() */
	before = v;
	CHECK(adapter_view(&v, 1u << 9) == DWL_TAG_VIEW_INVALID
			&& views_eq(&v, &before),
			"adapter rejects out-of-range without Alt+Tab fallback");

	/* arg_ui == 0 triggers previous() */
	CHECK(adapter_view(&v, 0u) == DWL_TAG_VIEW_CHANGED
			&& v.cur.mask == 1u && v.prev.mask == (1u << 2),
			"adapter arg_ui==0 toggles previous");

	/* toggleview adapter */
	CHECK(dwl_tag_views_toggle(&v, 1u << 5) == DWL_TAG_VIEW_CHANGED
			&& v.cur.mask == ((1u << 0) | (1u << 5)) && v.cur.primary == 0,
			"adapter toggleview combines tags");
}

int
main(void)
{
	test_mask_helpers();
	test_invalid_and_immutability();
	test_tag_count_tables();
	test_independent_outputs();
	test_adapter_idiom();

	printf("tags tests: %d groups, %d checks, %d failures\n",
			g_groups, g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
