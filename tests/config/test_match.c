/* Strict C11 tests for src/config/match.c (A2i). See LICENSE. */
#include "rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "test_match:%d: %s failed\n", __LINE__, #expr); \
	exit(EXIT_FAILURE); \
} } while (0)

static struct placement_rule
make_rule(const char *app_id, const char *title, const char *role,
		const char *output, const char *xclass, const char *move_to,
		uint32_t tags, int floating, int line)
{
	struct placement_rule r;

	memset(&r, 0, sizeof(r));
	if (app_id) snprintf(r.app_id, sizeof(r.app_id), "%s", app_id);
	if (title) snprintf(r.title, sizeof(r.title), "%s", title);
	if (role) snprintf(r.role, sizeof(r.role), "%s", role);
	if (output) snprintf(r.output, sizeof(r.output), "%s", output);
	if (xclass) snprintf(r.xclass, sizeof(r.xclass), "%s", xclass);
	if (move_to) snprintf(r.move_to, sizeof(r.move_to), "%s", move_to);
	r.tags = tags;
	r.floating = floating;
	r.line = line;
	return r;
}

static void
test_rule_matches(void)
{
	const struct rule_context native = {
		.app_id = "org.codeberg.dnkl.foot",
		.title = "Editor - caf\xc3\xa9.c",
		.role = "toplevel",
		.output = "HEADLESS-1",
		.xclass = NULL,
	};
	const struct rule_context x11 = {
		.app_id = NULL,
		.title = "Preferences Dialog",
		.role = "preferences",
		.output = "DP-1",
		.xclass = "XmessageApp",
	};
	const struct rule_context empty_ctx = { "", "", "", "", "" };
	const struct rule_context null_ctx = { NULL, NULL, NULL, NULL, NULL };
	struct placement_rule r;

	/* NULL pointers and empty rule (no matchers) never match. */
	r = make_rule(NULL, NULL, NULL, NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(NULL, &native) == 0);
	CHECK(rule_matches(&r, NULL) == 0);
	CHECK(rule_matches(&r, &native) == 0);

	/* Case-sensitive substring matching on app_id, title (including UTF-8), xclass. */
	r = make_rule("foot", NULL, NULL, NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 1);
	CHECK(rule_matches(&r, &x11) == 0);
	CHECK(rule_matches(&r, &empty_ctx) == 0);
	CHECK(rule_matches(&r, &null_ctx) == 0);

	r = make_rule("Foot", NULL, NULL, NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);

	r = make_rule(NULL, "caf\xc3\xa9", NULL, NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 1);
	r = make_rule(NULL, "editor", NULL, NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);

	r = make_rule(NULL, NULL, NULL, NULL, "message", NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &x11) == 1);
	CHECK(rule_matches(&r, &native) == 0);
	r = make_rule(NULL, NULL, NULL, NULL, "xmessage", NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &x11) == 0);

	/* Exact case-sensitive matching on role and output (substrings must fail). */
	r = make_rule(NULL, NULL, "toplevel", "HEADLESS-1", NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 1);
	CHECK(rule_matches(&r, &x11) == 0);
	CHECK(rule_matches(&r, &empty_ctx) == 0);
	CHECK(rule_matches(&r, &null_ctx) == 0);

	r = make_rule(NULL, NULL, "top", NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);
	r = make_rule(NULL, NULL, "Toplevel", NULL, NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);
	r = make_rule(NULL, NULL, NULL, "HEADLESS", NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);
	r = make_rule(NULL, NULL, NULL, "headless-1", NULL, NULL, 1u, -1, 1);
	CHECK(rule_matches(&r, &native) == 0);

	/* Multi-field AND matching; any single mismatch fails. */
	r = make_rule("foot", "Editor", "toplevel", "HEADLESS-1", NULL, NULL, 2u, 1, 5);
	CHECK(rule_matches(&r, &native) == 1);
	snprintf(r.xclass, sizeof(r.xclass), "foot");
	CHECK(rule_matches(&r, &native) == 0);

	r = make_rule(NULL, "Dialog", "preferences", "DP-1", "Xmessage", NULL, 0u, 1, 6);
	CHECK(rule_matches(&r, &x11) == 1);
	snprintf(r.output, sizeof(r.output), "DP-2");
	CHECK(rule_matches(&r, &x11) == 0);
}

static void
test_rules_equal(void)
{
	struct config_rules a, b;
	size_t i;

	memset(&a, 0xAA, sizeof(a));
	memset(&b, 0x55, sizeof(b));
	a.count = 0;
	b.count = 0;

	/* NULL and out-of-range counts rejected; empty rulesets ignore unused items. */
	CHECK(rules_equal(NULL, &b) == 0);
	CHECK(rules_equal(&a, NULL) == 0);
	CHECK(rules_equal(NULL, NULL) == 0);
	CHECK(rules_equal(&a, &b) == 1);
	a.count = CONFIG_RULES_MAX + 1;
	b.count = CONFIG_RULES_MAX + 1;
	CHECK(rules_equal(&a, &b) == 0);

	/* Identical rules differing only in line, trailing NUL padding, and tail slots. */
	a.count = 2;
	b.count = 2;
	a.items[0] = make_rule("foot", "shell", "toplevel", "HEADLESS-1", NULL, "DP-1", 4u, 1, 10);
	a.items[1] = make_rule(NULL, NULL, "dialog", NULL, "XTerm", NULL, 0u, 0, 20);
	b.items[0] = make_rule("foot", "shell", "toplevel", "HEADLESS-1", NULL, "DP-1", 4u, 1, 99);
	b.items[1] = make_rule(NULL, NULL, "dialog", NULL, "XTerm", NULL, 0u, 0, 105);
	b.items[0].app_id[10] = 'Z'; /* trailing bytes after NUL must be ignored */
	b.items[2] = make_rule("unused", NULL, NULL, NULL, NULL, NULL, 9u, 1, 300);
	CHECK(rules_equal(&a, &b) == 1);

	/* Order matters. */
	b.items[0] = a.items[1];
	b.items[1] = a.items[0];
	CHECK(rules_equal(&a, &b) == 0);

	/* Count matters. */
	b = a;
	b.count = 1;
	CHECK(rules_equal(&a, &b) == 0);

	/* Every single semantic field difference is detected. */
	b = a; snprintf(b.items[0].app_id, sizeof(b.items[0].app_id), "alacritty");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[0].title, sizeof(b.items[0].title), "other");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[0].role, sizeof(b.items[0].role), "dialog");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[0].output, sizeof(b.items[0].output), "HEADLESS-2");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[1].xclass, sizeof(b.items[1].xclass), "URxvt");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[0].move_to, sizeof(b.items[0].move_to), "DP-2");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; b.items[0].tags = 8u;
	CHECK(rules_equal(&a, &b) == 0);
	b = a; b.items[0].floating = 0;
	CHECK(rules_equal(&a, &b) == 0);
	b = a; b.items[1].floating = -1;
	CHECK(rules_equal(&a, &b) == 0);

	/* Both border_color and focus_color participate in semantic equality. */
	snprintf(a.items[0].border_color, sizeof(a.items[0].border_color), "#112233");
	snprintf(a.items[0].focus_color, sizeof(a.items[0].focus_color), "#aabbcc");
	b = a;
	b.items[0].line = 404;
	CHECK(rules_equal(&a, &b) == 1);
	b = a; snprintf(b.items[0].border_color, sizeof(b.items[0].border_color), "#112234");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; b.items[0].border_color[0] = '\0';
	CHECK(rules_equal(&a, &b) == 0);
	b = a; snprintf(b.items[0].focus_color, sizeof(b.items[0].focus_color), "#aabbcd");
	CHECK(rules_equal(&a, &b) == 0);
	b = a; b.items[0].focus_color[0] = '\0';
	CHECK(rules_equal(&a, &b) == 0);
	/* Trailing bytes after NUL in empty color strings are ignored. */
	b = a;
	a.items[1].border_color[0] = '\0'; a.items[1].border_color[2] = 'x';
	b.items[1].border_color[0] = '\0'; b.items[1].border_color[2] = 'y';
	CHECK(rules_equal(&a, &b) == 1);

	/* Full capacity CONFIG_RULES_MAX comparison. */
	a.count = CONFIG_RULES_MAX;
	b.count = CONFIG_RULES_MAX;
	for (i = 0; i < CONFIG_RULES_MAX; i++) {
		a.items[i] = make_rule("app", NULL, NULL, NULL, NULL, NULL, (uint32_t)(i + 1), -1, (int)i);
		b.items[i] = make_rule("app", NULL, NULL, NULL, NULL, NULL, (uint32_t)(i + 1), -1, (int)(i + 50));
	}
	CHECK(rules_equal(&a, &b) == 1);
	b.items[CONFIG_RULES_MAX - 1].tags = 999u;
	CHECK(rules_equal(&a, &b) == 0);
}

static void
set_colors(struct placement_rule *r, const char *border, const char *focus)
{
	if (border)
		snprintf(r->border_color, sizeof(r->border_color), "%s", border);
	if (focus)
		snprintf(r->focus_color, sizeof(r->focus_color), "%s", focus);
}

static int
trace_empty(struct rule_trace t)
{
	return t.placement_matches == 0 && t.style_matches == 0
		&& t.floating == 0 && t.tags == 0 && t.move_to == 0
		&& t.border_color == 0 && t.focus_color == 0;
}

static void
test_rule_trace(void)
{
	const struct rule_context ctx = {
		.app_id = "org.codeberg.dnkl.foot",
		.title = "Editor",
		.role = "toplevel",
		.output = "DP-1",
		.xclass = NULL,
	};
	struct config_rules rules;
	struct rule_trace t;
	size_t i;

	/* NULL, empty, and oversized inputs return zeroed trace safely. */
	memset(&rules, 0xAA, sizeof(rules));
	rules.count = 0;
	CHECK(trace_empty(rule_trace(NULL, &ctx)));
	CHECK(trace_empty(rule_trace(&rules, NULL)));
	CHECK(trace_empty(rule_trace(NULL, NULL)));
	CHECK(trace_empty(rule_trace(&rules, &ctx)));
	rules.count = CONFIG_RULES_MAX + 1;
	CHECK(trace_empty(rule_trace(&rules, &ctx)));

	/* Non-matching rules and matching rule with no actions leave trace empty. */
	memset(&rules, 0, sizeof(rules));
	rules.count = 2;
	rules.items[0] = make_rule("alacritty", NULL, NULL, NULL, NULL, "DP-2", 2u, 1, 1);
	set_colors(&rules.items[0], "#111111", "#222222");
	rules.items[1] = make_rule("foot", NULL, NULL, NULL, NULL, NULL, 0u, -1, 2);
	CHECK(trace_empty(rule_trace(&rules, &ctx)));

	/* Separate placement-only, style-only, mixed, partial overrides, and non-matches. */
	memset(&rules, 0, sizeof(rules));
	rules.count = 6;
	/* Rule 1 (bit 0): placement-only (floating=1, tags=2) */
	rules.items[0] = make_rule("foot", NULL, NULL, NULL, NULL, NULL, 2u, 1, 10);
	/* Rule 2 (bit 1): style-only (border_color only) */
	rules.items[1] = make_rule(NULL, "Editor", NULL, NULL, NULL, NULL, 0u, -1, 20);
	set_colors(&rules.items[1], "#112233", NULL);
	/* Rule 3 (bit 2): non-matching (wrong output) */
	rules.items[2] = make_rule("foot", NULL, NULL, "DP-2", NULL, "DP-2", 8u, 0, 30);
	set_colors(&rules.items[2], "#999999", "#888888");
	/* Rule 4 (bit 3): mixed (floating=0 overrides rule 1, move_to="DP-2", focus_color) */
	rules.items[3] = make_rule(NULL, NULL, "toplevel", "DP-1", NULL, "DP-2", 0u, 0, 40);
	set_colors(&rules.items[3], NULL, "#445566");
	/* Rule 5 (bit 4): style-only overriding border_color only */
	rules.items[4] = make_rule("foot", "Editor", NULL, NULL, NULL, NULL, 0u, -1, 50);
	set_colors(&rules.items[4], "#abcdef", NULL);
	/* Rule 6 (bit 5): placement-only overriding tags only */
	rules.items[5] = make_rule("foot", NULL, "toplevel", NULL, NULL, NULL, 4u, -1, 60);

	t = rule_trace(&rules, &ctx);
	CHECK(t.placement_matches == (UINT32_C(1) << 0 | UINT32_C(1) << 3 | UINT32_C(1) << 5));
	CHECK(t.style_matches == (UINT32_C(1) << 1 | UINT32_C(1) << 3 | UINT32_C(1) << 4));
	CHECK(t.floating == 4);
	CHECK(t.tags == 6);
	CHECK(t.move_to == 4);
	CHECK(t.border_color == 5);
	CHECK(t.focus_color == 4);

	/* Index 32 (items[31], bit 31 = 0x80000000u, 1-based winner 32). */
	memset(&rules, 0, sizeof(rules));
	rules.count = CONFIG_RULES_MAX;
	for (i = 0; i < CONFIG_RULES_MAX; i++)
		rules.items[i] = make_rule("nomatch", NULL, NULL, NULL, NULL, NULL, 1u, -1, (int)(i + 1));
	rules.items[0] = make_rule("foot", NULL, NULL, NULL, NULL, "DP-1", 1u, 1, 1);
	set_colors(&rules.items[0], "#102030", "#405060");
	rules.items[31] = make_rule("foot", NULL, NULL, "DP-1", NULL, NULL, 16u, -1, 32);
	set_colors(&rules.items[31], NULL, "#00ff00");

	t = rule_trace(&rules, &ctx);
	CHECK(t.placement_matches == (UINT32_C(1) | (UINT32_C(1) << 31)));
	CHECK(t.style_matches == (UINT32_C(1) | (UINT32_C(1) << 31)));
	CHECK(t.floating == 1);
	CHECK(t.tags == 32);
	CHECK(t.move_to == 1);
	CHECK(t.border_color == 1);
	CHECK(t.focus_color == 32);
}

int
main(void)
{
	test_rule_matches();
	test_rules_equal();
	test_rule_trace();
	puts("PASS placement rule matching, tracing and ordered semantic equality");
	return 0;
}
