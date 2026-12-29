/* Pure length-delimited parser for runtime shortcut chords (A2f). See LICENSE. */
#include "bindings.h"

#include <string.h>

static unsigned char
ascii_lower(unsigned char c)
{
	return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int
ieq(const char *s, size_t len, const char *lit)
{
	size_t i;

	for (i = 0; i < len; i++) {
		if (lit[i] == '\0' || ascii_lower((unsigned char)s[i])
				!= ascii_lower((unsigned char)lit[i]))
			return 0;
	}
	return lit[len] == '\0';
}

static unsigned
parse_mod(const char *s, size_t len)
{
	if (ieq(s, len, "Alt")) return BIND_ALT;
	if (ieq(s, len, "Ctrl")) return BIND_CTRL;
	if (ieq(s, len, "Shift")) return BIND_SHIFT;
	if (ieq(s, len, "Super")) return BIND_SUPER;
	return 0;
}

static int
parse_key(const char *s, size_t len, char out[8])
{
	static const char *const names[] = {
		"Left", "Right", "Up", "Down", "Tab", "Return", "space"
	};
	size_t i;

	if (len == 1) {
		unsigned char c = (unsigned char)s[0];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9')) {
			out[0] = (char)ascii_lower(c);
			out[1] = '\0';
			return 1;
		}
		return 0;
	}
	for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		if (ieq(s, len, names[i])) {
			memcpy(out, names[i], strlen(names[i]) + 1);
			return 1;
		}
	}
	return 0;
}

int
config_chord(const char *text, size_t len, struct binding_chord *out)
{
	struct binding_chord res = {0};
	size_t pos = 0;

	if (!text || !out || len == 0)
		return 0;

	for (;;) {
		size_t start = pos;
		size_t tok_len;
		unsigned bit;

		while (pos < len && text[pos] != '+')
			pos++;
		tok_len = pos - start;
		if (tok_len == 0)
			return 0;
		if (pos == len) {
			if (!(res.mods & (BIND_ALT | BIND_SUPER))
					|| !parse_key(text + start, tok_len, res.key))
				return 0;
			*out = res;
			return 1;
		}
		bit = parse_mod(text + start, tok_len);
		if (!bit || (res.mods & bit))
			return 0;
		res.mods |= bit;
		pos++;
	}
}
