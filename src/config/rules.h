#ifndef DWL_CONFIG_RULES_H
#define DWL_CONFIG_RULES_H

#include <stddef.h>
#include <stdint.h>

#define CONFIG_RULES_MAX 32
_Static_assert(CONFIG_RULES_MAX <= 32, "rule trace masks are 32 bits");
#define CONFIG_RULE_TEXT 128

struct placement_rule {
	char app_id[CONFIG_RULE_TEXT], title[CONFIG_RULE_TEXT];
	char role[CONFIG_RULE_TEXT], output[CONFIG_RULE_TEXT], xclass[CONFIG_RULE_TEXT];
	char move_to[CONFIG_RULE_TEXT];
	char border_color[8], focus_color[8]; /* lowercase #rrggbb or empty */
	uint32_t tags;
	int floating; /* -1 omitted, 0 tiled, 1 floating */
	int line;
};

struct config_rules {
	size_t count;
	struct placement_rule items[CONFIG_RULES_MAX];
};

struct rule_context {
	const char *app_id, *title, *role, *output, *xclass;
};

/* Matching rules by phase. Bit 0 and winner 1 refer to the first rule.
 * A zero winner means no runtime override for this field. */
struct rule_trace {
	uint32_t placement_matches, style_matches;
	unsigned floating, tags, move_to, border_color, focus_color;
};

struct rule_trace rule_trace(const struct config_rules *rules, const struct rule_context *ctx);

struct config_error;
struct toml_datum_t;
int config_rules_parse(const struct toml_datum_t *array, struct config_rules *out,
		struct config_error *error);
int rule_matches(const struct placement_rule *rule, const struct rule_context *ctx);
int rules_equal(const struct config_rules *a, const struct config_rules *b);

#endif
