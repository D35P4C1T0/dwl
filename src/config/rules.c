/* Strict TOML parser and validator for runtime [[rules]] (B2i). */
#include "rules.h"
#include "runtime.h"
#include "../vendor/tomlc17/tomlc17.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define RULE_TAGS_MAX INT32_MAX

#ifdef __GNUC__
__attribute__((format(printf, 3, 4)))
#endif
static int
fail(struct config_error *error, int line, const char *fmt, ...)
{
	va_list ap;

	if (error) {
		error->line = line > 0 ? line : 0;
		va_start(ap, fmt);
		vsnprintf(error->message, sizeof(error->message), fmt, ap);
		va_end(ap);
	}
	return 0;
}

static int
key_eq(const char *key, int klen, const char *lit)
{
	size_t n = strlen(lit);

	return key && klen >= 0 && (size_t)klen == n && !memcmp(key, lit, n);
}

/* config_parse enables tomlc17 UTF-8 validation for the entire input. */
static int
parse_rule_string(const char *field, toml_datum_t val, int fallback_line,
		char dst[CONFIG_RULE_TEXT], struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;
	const char *s;
	int len, i;

	if (val.type != TOML_STRING)
		return fail(error, ln, "rule %s must be a non-empty string", field);
	s = val.u.str.ptr;
	len = val.u.str.len;
	if (!s || len < 0)
		return fail(error, ln, "rule %s string is invalid", field);
	if (memchr(s, '\0', (size_t)len))
		return fail(error, ln, "rule %s must not contain NUL bytes", field);
	if (len == 0)
		return fail(error, ln, "rule %s must not be empty (1 to %d bytes)",
				field, CONFIG_RULE_TEXT - 1);
	if (len >= CONFIG_RULE_TEXT)
		return fail(error, ln, "rule %s exceeds %d byte limit",
				field, CONFIG_RULE_TEXT - 1);
	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c < 0x20 || c == 0x7f)
			return fail(error, ln,
					"rule %s must not contain ASCII control characters or DEL", field);
	}

	memcpy(dst, s, (size_t)len);
	dst[len] = '\0';
	return 1;
}

static int
parse_rule_color(const char *field, toml_datum_t val, int fallback_line,
		char dst[8], struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;
	const char *s;
	char out[8];
	int len, i;

	if (val.type != TOML_STRING)
		return fail(error, ln, "rule %s must be a \"#RRGGBB\" color string", field);
	s = val.u.str.ptr;
	len = val.u.str.len;
	if (!s || len < 0)
		return fail(error, ln, "rule %s string is invalid", field);
	if (memchr(s, '\0', (size_t)len))
		return fail(error, ln, "rule %s must not contain NUL bytes", field);
	if (len != 7 || s[0] != '#')
		return fail(error, ln, "rule %s must be an opaque #RRGGBB hex color", field);
	out[0] = '#';
	for (i = 1; i < 7; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c >= '0' && c <= '9')
			out[i] = (char)c;
		else if (c >= 'a' && c <= 'f')
			out[i] = (char)c;
		else if (c >= 'A' && c <= 'F')
			out[i] = (char)(c + ('a' - 'A'));
		else
			return fail(error, ln, "rule %s must be an opaque #RRGGBB hex color", field);
	}
	out[7] = '\0';
	memcpy(dst, out, sizeof(out));
	return 1;
}

static int
parse_rule(toml_datum_t elem, int fallback_line, struct placement_rule *rule,
		struct config_error *error)
{
	int rule_line = elem.lineno > 0 ? elem.lineno : 0;
	int has_match = 0, has_action = 0, j;

	if (elem.type != TOML_TABLE)
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"rules entries must be tables; use [[rules]]");
	if (elem.u.tab.size < 0 || (elem.u.tab.size > 0
			&& (!elem.u.tab.key || !elem.u.tab.len || !elem.u.tab.value)))
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"invalid rule table");

	rule->floating = -1;
	for (j = 0; j < elem.u.tab.size; j++) {
		const char *key = elem.u.tab.key[j];
		int klen = elem.u.tab.len[j];
		toml_datum_t val = elem.u.tab.value[j];
		int ln = val.lineno > 0 ? val.lineno : (rule_line > 0 ? rule_line : fallback_line);

		if (rule_line == 0 && val.lineno > 0)
			rule_line = val.lineno;
		if (!key || klen < 0 || memchr(key, '\0', (size_t)klen))
			return fail(error, ln, "rule key contains NUL byte; use supported rule keys");

		if (key_eq(key, klen, "floating")) {
			if (val.type != TOML_BOOLEAN)
				return fail(error, ln, "rule floating must be a boolean (true or false)");
			rule->floating = val.u.boolean ? 1 : 0;
			has_action = 1;
		} else if (key_eq(key, klen, "tags")) {
			if (val.type != TOML_INT64)
				return fail(error, ln, "rule tags must be an integer mask from 1 to %d",
						RULE_TAGS_MAX);
			if (val.u.int64 < 1 || val.u.int64 > RULE_TAGS_MAX)
				return fail(error, ln,
						"rule tags value %lld out of range; expected an integer mask from 1 to %d",
						(long long)val.u.int64, RULE_TAGS_MAX);
			rule->tags = (uint32_t)val.u.int64;
			rule_line = ln; /* Report the mask field if TAGCOUNT rejects it. */
			has_action = 1;
		} else if (key_eq(key, klen, "border_color")) {
			if (!parse_rule_color("border_color", val, ln, rule->border_color, error))
				return 0;
			has_action = 1;
		} else if (key_eq(key, klen, "focus_color")) {
			if (!parse_rule_color("focus_color", val, ln, rule->focus_color, error))
				return 0;
			has_action = 1;
		} else {
			const struct { const char *name; char *dst; } fields[] = {
				{ "app_id", rule->app_id }, { "title", rule->title },
				{ "role", rule->role }, { "output", rule->output },
				{ "xclass", rule->xclass }, { "move_to", rule->move_to },
				{ NULL, NULL }
			};
			size_t i;

			for (i = 0; fields[i].name; i++)
				if (key_eq(key, klen, fields[i].name))
					break;
			if (!fields[i].name) {
				char shown[40];
				config_format_text(key, klen, shown, sizeof(shown));
				return fail(error, ln, "unknown rule key '%s'; use app_id, title, role, "
						"output, xclass, floating, tags, move_to, border_color or focus_color",
						shown);
			}
			if (!parse_rule_string(fields[i].name, val, ln, fields[i].dst, error))
				return 0;
			if (fields[i].dst == rule->move_to)
				has_action = 1;
			else
				has_match = 1;
		}
	}

	if (!has_match)
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"rule must specify at least one matcher (app_id, title, role, output, or xclass)");
	if (!has_action)
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"rule must specify at least one action (floating, tags, move_to, border_color, or focus_color)");

	rule->line = rule_line > 0 ? rule_line : fallback_line;
	return 1;
}

int
config_rules_parse(const struct toml_datum_t *array, struct config_rules *out,
		struct config_error *error)
{
	struct config_rules cand;
	int fallback_line, i;

	if (!array || !out)
		return fail(error, 0, "invalid rules parser arguments");
	fallback_line = array->lineno > 0 ? array->lineno : 0;
	if (array->type != TOML_ARRAY)
		return fail(error, fallback_line,
				"rules must be an array of tables; use [[rules]]");
	if (array->u.arr.size < 0 || (array->u.arr.size > 0 && !array->u.arr.elem))
		return fail(error, fallback_line, "invalid rules array");
	if (array->u.arr.size > CONFIG_RULES_MAX) {
		int ln = array->u.arr.elem[CONFIG_RULES_MAX].lineno;
		return fail(error, ln > 0 ? ln : fallback_line,
				"rules exceed %d entries; remove extra [[rules]] entries",
				CONFIG_RULES_MAX);
	}

	memset(&cand, 0, sizeof(cand));
	for (i = 0; i < array->u.arr.size; i++) {
		if (!parse_rule(array->u.arr.elem[i], fallback_line, &cand.items[i], error))
			return 0;
		cand.count++;
	}

	*out = cand;
	if (error) {
		error->line = 0;
		error->message[0] = '\0';
	}
	return 1;
}
