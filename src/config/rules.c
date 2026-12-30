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

static int
valid_utf8(const unsigned char *s, size_t len)
{
	size_t i = 0;

	while (i < len) {
		unsigned char b0 = s[i];
		if (b0 < 0x80) {
			i++;
		} else if (b0 >= 0xc2 && b0 <= 0xdf) {
			if (i + 1 >= len || (s[i + 1] & 0xc0) != 0x80)
				return 0;
			i += 2;
		} else if (b0 >= 0xe0 && b0 <= 0xef) {
			if (i + 2 >= len || (s[i + 1] & 0xc0) != 0x80 || (s[i + 2] & 0xc0) != 0x80)
				return 0;
			if ((b0 == 0xe0 && s[i + 1] < 0xa0) || (b0 == 0xed && s[i + 1] >= 0xa0))
				return 0;
			i += 3;
		} else if (b0 >= 0xf0 && b0 <= 0xf4) {
			if (i + 3 >= len || (s[i + 1] & 0xc0) != 0x80
					|| (s[i + 2] & 0xc0) != 0x80 || (s[i + 3] & 0xc0) != 0x80)
				return 0;
			if ((b0 == 0xf0 && s[i + 1] < 0x90) || (b0 == 0xf4 && s[i + 1] > 0x8f))
				return 0;
			i += 4;
		} else {
			return 0;
		}
	}
	return 1;
}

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
	if (!valid_utf8((const unsigned char *)s, (size_t)len))
		return fail(error, ln, "rule %s must be valid UTF-8", field);

	memcpy(dst, s, (size_t)len);
	dst[len] = '\0';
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

		if (key_eq(key, klen, "app_id")) {
			if (!parse_rule_string("app_id", val, ln, rule->app_id, error))
				return 0;
			has_match = 1;
		} else if (key_eq(key, klen, "title")) {
			if (!parse_rule_string("title", val, ln, rule->title, error))
				return 0;
			has_match = 1;
		} else if (key_eq(key, klen, "role")) {
			if (!parse_rule_string("role", val, ln, rule->role, error))
				return 0;
			has_match = 1;
		} else if (key_eq(key, klen, "output")) {
			if (!parse_rule_string("output", val, ln, rule->output, error))
				return 0;
			has_match = 1;
		} else if (key_eq(key, klen, "xclass")) {
			if (!parse_rule_string("xclass", val, ln, rule->xclass, error))
				return 0;
			has_match = 1;
		} else if (key_eq(key, klen, "move_to")) {
			if (!parse_rule_string("move_to", val, ln, rule->move_to, error))
				return 0;
			has_action = 1;
		} else if (key_eq(key, klen, "floating")) {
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
			has_action = 1;
		} else if (klen == 0) {
			return fail(error, ln,
					"unknown empty rule key; allowed keys are app_id, title, role, output, xclass, floating, tags, move_to");
		} else {
			char shown[40];
			config_format_text(key, klen, shown, sizeof(shown));
			return fail(error, ln,
					"unknown rule key '%s'; allowed keys are app_id, title, role, output, xclass, floating, tags, move_to",
					shown);
		}
	}

	if (!has_match)
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"rule must specify at least one matcher (app_id, title, role, output, or xclass)");
	if (!has_action)
		return fail(error, rule_line > 0 ? rule_line : fallback_line,
				"rule must specify at least one action (floating, tags, or move_to)");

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
				"rules exceeds %d entries; remove extra [[rules]] entries",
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
