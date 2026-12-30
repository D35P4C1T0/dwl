#ifndef DWL_CONFIG_RULES_H
#define DWL_CONFIG_RULES_H

#include <stddef.h>
#include <stdint.h>

#define CONFIG_RULES_MAX 32
#define CONFIG_RULE_TEXT 128

struct placement_rule {
	char app_id[CONFIG_RULE_TEXT], title[CONFIG_RULE_TEXT];
	char role[CONFIG_RULE_TEXT], output[CONFIG_RULE_TEXT], xclass[CONFIG_RULE_TEXT];
	char move_to[CONFIG_RULE_TEXT];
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

struct config_error;
struct toml_datum_t;
int config_rules_parse(const struct toml_datum_t *array, struct config_rules *out,
		struct config_error *error);
int rule_matches(const struct placement_rule *rule, const struct rule_context *ctx);
int rules_equal(const struct config_rules *a, const struct config_rules *b);

#endif
