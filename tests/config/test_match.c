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

int
main(void)
{
	test_rule_matches();
	test_rules_equal();
	puts("PASS placement rule matching and ordered semantic equality");
	return 0;
}
