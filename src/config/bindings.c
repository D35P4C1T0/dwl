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

static void
format_text(const char *s, int len, char *dst, size_t cap)
{
	size_t out = 0, lim = cap > 4 ? cap - 4 : cap - 1;
	int i, trunc = 0;

	for (i = 0; s && i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (out >= cap - 1) {
			trunc = 1;
			break;
		}
		dst[out++] = (c < 0x20 || c == 0x7f) ? '?' : (char)c;
	}
	if (trunc && cap > 4) {
		out = out > lim ? lim : out;
		while (out > 0 && ((unsigned char)dst[out - 1] & 0xc0) == 0x80)
			out--;
		if (out > 0 && ((unsigned char)dst[out - 1] & 0x80) != 0)
			out--;
		memcpy(dst + out, "...", 3);
		out += 3;
	}
	dst[out] = '\0';
}

static int
parse_action(const char *s, size_t len, enum binding_action *out)
{
	static const struct { const char *name; enum binding_action act; } map[] = {
		{ "previous", BIND_PREVIOUS }, { "togglegaps", BIND_TOGGLEGAPS },
		{ "focus-left", BIND_FOCUS_LEFT }, { "focus-right", BIND_FOCUS_RIGHT },
		{ "focus-up", BIND_FOCUS_UP }, { "focus-down", BIND_FOCUS_DOWN },
		{ "swap-left", BIND_SWAP_LEFT }, { "swap-right", BIND_SWAP_RIGHT },
		{ "swap-up", BIND_SWAP_UP }, { "swap-down", BIND_SWAP_DOWN },
	};
	size_t i;

	for (i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
		if (len == strlen(map[i].name) && !memcmp(s, map[i].name, len)) {
			*out = map[i].act;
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
			format_text(key, klen, shown, sizeof(shown));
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
			format_text(val.u.str.ptr, val.u.str.len, shown, sizeof(shown));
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
