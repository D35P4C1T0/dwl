/* Strict TOML parser and validator for runtime [bindings] (B2f). */
#include "bindings.h"
#include "runtime.h"
#include "../vendor/tomlc17/tomlc17.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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

static const char *const action_names[] = {
	[BIND_PREVIOUS] = "previous",
	[BIND_TOGGLEGAPS] = "togglegaps",
	[BIND_FOCUS_LEFT] = "focus-left",
	[BIND_FOCUS_RIGHT] = "focus-right",
	[BIND_FOCUS_UP] = "focus-up",
	[BIND_FOCUS_DOWN] = "focus-down",
	[BIND_SWAP_LEFT] = "swap-left",
	[BIND_SWAP_RIGHT] = "swap-right",
	[BIND_SWAP_UP] = "swap-up",
	[BIND_SWAP_DOWN] = "swap-down",
};

const char *
config_action_name(enum binding_action action)
{
	return (size_t)action < sizeof(action_names) / sizeof(*action_names)
			? action_names[action] : "unknown";
}

static int
parse_action(const char *s, size_t len, enum binding_action *out)
{
	size_t i;

	for (i = 0; i < sizeof(action_names) / sizeof(*action_names); i++) {
		if (len == strlen(action_names[i]) && !memcmp(s, action_names[i], len)) {
			*out = (enum binding_action)i;
			return 1;
		}
	}
	return 0;
}

int
config_bindings_parse(const struct toml_datum_t *table,
		struct config_bindings *out, struct config_error *error)
{
	struct config_bindings cand;
	int lines[CONFIG_BINDINGS_MAX], i;

	if (!table || !out)
		return fail(error, 0, "invalid bindings parser arguments");
	if (table->type != TOML_TABLE)
		return fail(error, table->lineno, "bindings must be a table; use [bindings]");
	if (table->u.tab.size < 0 || (table->u.tab.size > 0
			&& (!table->u.tab.key || !table->u.tab.len || !table->u.tab.value)))
		return fail(error, table->lineno, "invalid bindings table");
	if (table->u.tab.size > CONFIG_BINDINGS_MAX) {
		int ln = table->u.tab.value[CONFIG_BINDINGS_MAX].lineno;
		return fail(error, ln > 0 ? ln : table->lineno,
				"bindings exceeds %d shortcuts; remove extra entries", CONFIG_BINDINGS_MAX);
	}

	memset(&cand, 0, sizeof(cand));
	for (i = 0; i < table->u.tab.size; i++) {
		const char *key = table->u.tab.key[i];
		toml_datum_t val = table->u.tab.value[i];
		int klen = table->u.tab.len[i], ln = val.lineno > 0 ? val.lineno : 0;
		struct binding_chord chord;
		enum binding_action act;
		char cstr[32], shown[40];
		size_t j;

		if (!key || klen < 0 || memchr(key, '\0', (size_t)klen))
			return fail(error, ln, "binding shortcut contains NUL byte; use e.g. \"Alt+j\"");
		memset(&chord, 0, sizeof(chord));
		if (!config_chord(key, (size_t)klen, &chord)) {
			config_format_text(key, klen, shown, sizeof(shown));
			return fail(error, ln, "invalid shortcut '%s'; require Alt or Super plus key", shown);
		}
		snprintf(cstr, sizeof(cstr), "%s%s%s%s%s", (chord.mods & BIND_ALT) ? "Alt+" : "",
				(chord.mods & BIND_CTRL) ? "Ctrl+" : "", (chord.mods & BIND_SHIFT) ? "Shift+" : "",
				(chord.mods & BIND_SUPER) ? "Super+" : "", chord.key);
		if (val.type != TOML_STRING)
			return fail(error, ln, "binding '%s' action must be a string; use e.g. \"previous\"", cstr);
		if (!val.u.str.ptr || val.u.str.len < 0 || memchr(val.u.str.ptr, '\0', (size_t)val.u.str.len))
			return fail(error, ln, "binding '%s' action contains NUL byte; use a supported action", cstr);
		if (!parse_action(val.u.str.ptr, (size_t)val.u.str.len, &act)) {
			config_format_text(val.u.str.ptr, val.u.str.len, shown, sizeof(shown));
			return fail(error, ln, "unknown action '%s' for '%s'; use previous, togglegaps, focus-*, or swap-*", shown, cstr);
		}
		for (j = 0; j < cand.count; j++)
			if (cand.items[j].chord.mods == chord.mods && !strcmp(cand.items[j].chord.key, chord.key))
				return lines[j] > 0 && ln > 0
						? fail(error, ln, "duplicate binding '%s' on lines %d and %d; remove or remap one", cstr, lines[j], ln)
						: fail(error, ln, "duplicate binding '%s'; remove or remap one", cstr);
		lines[cand.count] = ln;
		cand.items[cand.count].chord = chord;
		cand.items[cand.count++].action = act;
	}
	*out = cand;
	if (error) {
		error->line = 0;
		error->message[0] = '\0';
	}
	return 1;
}
