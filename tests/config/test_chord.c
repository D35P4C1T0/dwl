/* Strict tests for src/config/chord.c (A2f). See LICENSE. */
#include "bindings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "test_chord:%d: %s failed\n", __LINE__, #expr); \
	exit(EXIT_FAILURE); \
} } while (0)

static void
expect_ok(const char *text, size_t len, unsigned mods, const char *key)
{
	struct binding_chord out = { 999u, "SENTINL" };
	char *exact = malloc(len ? len : 1);

	CHECK(exact != NULL);
	memcpy(exact, text, len);
	CHECK(config_chord(exact, len, &out) == 1);
	CHECK(out.mods == mods && strcmp(out.key, key) == 0);
	free(exact);
}

static void
expect_bad(const char *text, size_t len)
{
	const struct binding_chord sentinel = { 0x5Au, "KEEPME!" };
	struct binding_chord out = sentinel;
	char *exact = (text && len) ? malloc(len) : NULL;

	CHECK(!(text && len) || exact != NULL);
	if (exact)
		memcpy(exact, text, len);
	CHECK(config_chord(exact ? exact : text, len, &out) == 0);
	CHECK(memcmp(&out, &sentinel, sizeof(out)) == 0);
	free(exact);
}

int
main(void)
{
	static const struct { const char *s; unsigned m; const char *k; } ok[] = {
		{ "Alt+j", BIND_ALT, "j" },
		{ "ALT+J", BIND_ALT, "j" },
		{ "Super+0", BIND_SUPER, "0" },
		{ "super+9", BIND_SUPER, "9" },
		{ "alt+LEFT", BIND_ALT, "Left" },
		{ "SuPeR+rIgHt", BIND_SUPER, "Right" },
		{ "Alt+UP", BIND_ALT, "Up" },
		{ "Super+down", BIND_SUPER, "Down" },
		{ "Alt+TAB", BIND_ALT, "Tab" },
		{ "Super+return", BIND_SUPER, "Return" },
		{ "Alt+SPACE", BIND_ALT, "space" },
		{ "Shift+Ctrl+Alt+Z", BIND_ALT | BIND_CTRL | BIND_SHIFT, "z" },
		{ "ctrl+super+shift+alt+Return",
			BIND_ALT | BIND_CTRL | BIND_SHIFT | BIND_SUPER, "Return" },
		{ "Super+Alt+a", BIND_ALT | BIND_SUPER, "a" },
	};
	static const char *const bad[] = {
		"", "j", "Return", "Ctrl+j", "Shift+Left", "Ctrl+Shift+Tab",
		"+", "+Alt+j", "Alt+", "Alt+j+", "Alt++j", " Alt+j", "Alt+j ",
		"Alt + j", "Alt+\tj", "Alt+j\n", "Alt+Alt+j", "Alt+alt+j",
		"Shift+Alt+SHIFT+j", "Super+Ctrl+super+1", "Control+j", "Mod1+j",
		"Meta+j", "Alt+Enter", "Alt+Esc", "Alt+F1", "Alt+-", "Alt+ ",
		"Alt+Alt", "j+Alt", "Left+Alt", "Alt+\xc3\xa9",
	};
	struct binding_chord a, b;
	size_t i;

	for (i = 0; i < sizeof(ok) / sizeof(ok[0]); i++)
		expect_ok(ok[i].s, strlen(ok[i].s), ok[i].m, ok[i].k);
	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
		expect_bad(bad[i], strlen(bad[i]));

	/* Normalized order/case equivalence. */
	CHECK(config_chord("Shift+Alt+J", 11, &a) == 1
			&& config_chord("alt+shift+j", 11, &b) == 1);
	CHECK(a.mods == b.mods && strcmp(a.key, b.key) == 0);

	/* Strict non-NUL-terminated slices and embedded NUL rejection. */
	expect_ok(&"xxAlt+TabXX"[2], 7, BIND_ALT, "Tab");
	expect_ok("Alt+j+junk", 5, BIND_ALT, "j");
	expect_bad("\0", 1);
	expect_bad("Alt\0+j", 6);
	expect_bad("Alt+\0j", 6);
	expect_bad("Alt+j\0", 6);
	expect_bad("Alt+Tab\0", 8);

	/* NULL arguments leave caller state untouched. */
	expect_bad(NULL, 5);
	CHECK(config_chord("Alt+j", 5, NULL) == 0);

	puts("PASS shortcut chord parsing, normalization and strict slice checks");
	return 0;
}
