/* Pure window placement rule matching and semantic equality (A2i). See LICENSE. */
#include "rules.h"

#include <string.h>

static int
match_substr(const char *needle, const char *haystack)
{
	if (!needle[0])
		return 1;
	if (!haystack || !haystack[0])
		return 0;
	return strstr(haystack, needle) != NULL;
}

static int
match_exact(const char *expected, const char *actual)
{
	if (!expected[0])
		return 1;
	if (!actual || !actual[0])
		return 0;
	return strcmp(actual, expected) == 0;
}

int
rule_matches(const struct placement_rule *rule, const struct rule_context *ctx)
{
	if (!rule || !ctx)
		return 0;
	if (!rule->app_id[0] && !rule->title[0] && !rule->role[0]
			&& !rule->output[0] && !rule->xclass[0])
		return 0;
	return match_substr(rule->app_id, ctx->app_id)
		&& match_substr(rule->title, ctx->title)
		&& match_exact(rule->role, ctx->role)
		&& match_exact(rule->output, ctx->output)
		&& match_substr(rule->xclass, ctx->xclass);
}

static int
rule_equal(const struct placement_rule *a, const struct placement_rule *b)
{
	return strcmp(a->app_id, b->app_id) == 0
		&& strcmp(a->title, b->title) == 0
		&& strcmp(a->role, b->role) == 0
		&& strcmp(a->output, b->output) == 0
		&& strcmp(a->xclass, b->xclass) == 0
		&& strcmp(a->move_to, b->move_to) == 0
		&& strcmp(a->border_color, b->border_color) == 0
		&& strcmp(a->focus_color, b->focus_color) == 0
		&& a->tags == b->tags
		&& a->floating == b->floating;
}

int
rules_equal(const struct config_rules *a, const struct config_rules *b)
{
	size_t i;

	if (!a || !b || a->count != b->count || a->count > CONFIG_RULES_MAX)
		return 0;
	for (i = 0; i < a->count; i++) {
		if (!rule_equal(&a->items[i], &b->items[i]))
			return 0;
	}
	return 1;
}

struct rule_trace
rule_trace(const struct config_rules *rules, const struct rule_context *ctx)
{
	struct rule_trace trace = {0};
	size_t i;

	if (!rules || !ctx || rules->count > CONFIG_RULES_MAX)
		return trace;
	for (i = 0; i < rules->count; i++) {
		const struct placement_rule *r = &rules->items[i];
		int has_floating = r->floating == 0 || r->floating == 1;
		int has_placement = has_floating || r->tags != 0 || r->move_to[0] != '\0';
		int has_style = r->border_color[0] != '\0' || r->focus_color[0] != '\0';
		uint32_t bit;
		unsigned idx;

		if (!rule_matches(r, ctx))
			continue;
		bit = UINT32_C(1) << i;
		idx = (unsigned)(i + 1);
		if (has_placement) {
			trace.placement_matches |= bit;
			if (has_floating)
				trace.floating = idx;
			if (r->tags != 0)
				trace.tags = idx;
			if (r->move_to[0] != '\0')
				trace.move_to = idx;
		}
		if (has_style) {
			trace.style_matches |= bit;
			if (r->border_color[0] != '\0')
				trace.border_color = idx;
			if (r->focus_color[0] != '\0')
				trace.focus_color = idx;
		}
	}
	return trace;
}
