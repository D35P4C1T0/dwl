/*
 * Strict unit tests for src/ipc/json.c (Task B2a).
 */
#include "json.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

static void
check(int cond, const char *desc, int line)
{
	g_checks++;
	if (!cond) {
		fprintf(stderr, "FAIL [line %d]: %s\n", line, desc);
		g_failures++;
	}
}

#define CHECK(cond, desc) check((cond), (desc), __LINE__)

static int
is_valid_utf8(const char *s, size_t len)
{
	const unsigned char *p = (const unsigned char *)s;
	size_t i = 0;

	while (i < len) {
		unsigned char b0 = p[i];
		if (b0 < 0x80u) {
			i++;
		} else if (b0 >= 0xc2u && b0 <= 0xdfu && i + 1 < len
				&& (p[i + 1] & 0xc0u) == 0x80u) {
			i += 2;
		} else if (b0 == 0xe0u && i + 2 < len
				&& p[i + 1] >= 0xa0u && p[i + 1] <= 0xbfu
				&& (p[i + 2] & 0xc0u) == 0x80u) {
			i += 3;
		} else if (((b0 >= 0xe1u && b0 <= 0xecu) || (b0 >= 0xeeu && b0 <= 0xefu))
				&& i + 2 < len
				&& (p[i + 1] & 0xc0u) == 0x80u && (p[i + 2] & 0xc0u) == 0x80u) {
			i += 3;
		} else if (b0 == 0xedu && i + 2 < len
				&& p[i + 1] >= 0x80u && p[i + 1] <= 0x9fu
				&& (p[i + 2] & 0xc0u) == 0x80u) {
			i += 3;
		} else if (b0 == 0xf0u && i + 3 < len
				&& p[i + 1] >= 0x90u && p[i + 1] <= 0xbfu
				&& (p[i + 2] & 0xc0u) == 0x80u && (p[i + 3] & 0xc0u) == 0x80u) {
			i += 4;
		} else if (b0 >= 0xf1u && b0 <= 0xf3u && i + 3 < len
				&& (p[i + 1] & 0xc0u) == 0x80u && (p[i + 2] & 0xc0u) == 0x80u
				&& (p[i + 3] & 0xc0u) == 0x80u) {
			i += 4;
		} else if (b0 == 0xf4u && i + 3 < len
				&& p[i + 1] >= 0x80u && p[i + 1] <= 0x8fu
				&& (p[i + 2] & 0xc0u) == 0x80u && (p[i + 3] & 0xc0u) == 0x80u) {
			i += 4;
		} else {
			return 0;
		}
	}
	return 1;
}

/* 1. Typical IPC JSON reply construction. */
static void
test_basic_reply(void)
{
	char buf[256];
	struct json j;
	const char *exp = "{\"ok\":true,\"clients\":[{\"id\":42,\"title\":\"foot \\\"dev\\\"\"}]}";

	json_init(&j, buf, sizeof(buf));
	CHECK(!j.failed && j.len == 0 && buf[0] == '\0', "init empty");

	json_printf(&j, "{\"ok\":true,\"clients\":[{\"id\":%llu,\"title\":",
			(unsigned long long)42);
	json_string(&j, "foot \"dev\"");
	json_printf(&j, "}]}");

	CHECK(!j.failed, "reply built without failure");
	CHECK(j.len == strlen(exp) && strcmp(buf, exp) == 0, "reply matches exact JSON");
}

/* 2. Escaping controls, quotes, backslashes, empty, and NULL strings. */
static void
test_escaping(void)
{
	char buf[512];
	struct json j;
	char ctrl[32];
	int i;

	json_init(&j, buf, sizeof(buf));
	json_string(&j, NULL);
	CHECK(!j.failed && strcmp(buf, "\"\"") == 0, "NULL string emits empty JSON string");

	json_init(&j, buf, sizeof(buf));
	json_string(&j, "");
	CHECK(!j.failed && strcmp(buf, "\"\"") == 0, "empty string emits \"\"");

	json_init(&j, buf, sizeof(buf));
	json_string(&j, "\"\\\b\f\n\r\t");
	CHECK(!j.failed && strcmp(buf, "\"\\\"\\\\\\b\\f\\n\\r\\t\"") == 0,
			"quotes, backslash, and named control escapes");

	/* All remaining C0 control characters 0x01..0x1f + DEL 0x7f. */
	for (i = 1; i < 0x20; i++)
		ctrl[i - 1] = (char)i;
	ctrl[31] = '\0';
	json_init(&j, buf, sizeof(buf));
	json_string(&j, ctrl);
	CHECK(!j.failed, "all C0 controls fit");
	CHECK(strstr(buf, "\\u0001") != NULL && strstr(buf, "\\u0007") != NULL
			&& strstr(buf, "\\b\\t\\n\\u000b\\f\\r") != NULL
			&& strstr(buf, "\\u001b") != NULL && strstr(buf, "\\u001f") != NULL,
			"C0 control bytes escaped with \\u00xx and shorthands");
	for (i = 0; i < (int)j.len; i++)
		CHECK((unsigned char)buf[i] >= 0x20u && (unsigned char)buf[i] != 0x7fu,
				"no raw control bytes in escaped output");

	json_init(&j, buf, sizeof(buf));
	json_string(&j, "a\x7f" "b");
	CHECK(!j.failed && strcmp(buf, "\"a\\u007fb\"") == 0, "DEL 0x7f escaped as \\u007f");
}

/* 3. Valid UTF-8 preserved verbatim across 2-, 3-, and 4-byte boundaries. */
static void
test_valid_utf8_preserved(void)
{
	static const char *samples[] = {
		"\xc2\x80",             /* U+0080 (2-byte min) */
		"caf\xc3\xa9",          /* U+00E9 */
		"\xdf\xbf",             /* U+07FF (2-byte max) */
		"\xe0\xa0\x80",         /* U+0800 (3-byte min) */
		"\xe2\x82\xac",         /* U+20AC euro */
		"\xed\x9f\xbf",         /* U+D7FF (before surrogates) */
		"\xee\x80\x80",         /* U+E000 (after surrogates) */
		"\xef\xbf\xbf",         /* U+FFFF (3-byte max) */
		"\xf0\x90\x80\x80",     /* U+10000 (4-byte min) */
		"\xf0\x9f\x98\x80",     /* U+1F600 emoji */
		"\xf4\x8f\xbf\xbf",     /* U+10FFFF (4-byte max) */
	};
	char buf[128];
	struct json j;
	size_t i;

	for (i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
		size_t slen = strlen(samples[i]);
		json_init(&j, buf, sizeof(buf));
		json_string(&j, samples[i]);
		CHECK(!j.failed, "valid UTF-8 succeeds");
		CHECK(j.len == slen + 2 && buf[0] == '"' && buf[j.len - 1] == '"'
				&& memcmp(buf + 1, samples[i], slen) == 0,
				"valid UTF-8 bytes preserved verbatim");
		CHECK(is_valid_utf8(buf, j.len), "output is valid UTF-8");
	}
}

/* 4. Invalid UTF-8 sequences replaced safely with U+FFFD without OOB reads. */
static void
test_invalid_utf8_replacement(void)
{
	static const struct {
		const char *in;
		const char *exp;
		const char *desc;
	} cases[] = {
		{ "\x80", "\"\xef\xbf\xbd\"", "stray continuation 0x80" },
		{ "\xbf", "\"\xef\xbf\xbd\"", "stray continuation 0xbf" },
		{ "\xc0\xaf", "\"\xef\xbf\xbd\xef\xbf\xbd\"", "overlong 2-byte 0xc0 0xaf" },
		{ "\xc1\xbf", "\"\xef\xbf\xbd\xef\xbf\xbd\"", "overlong 2-byte 0xc1 0xbf" },
		{ "\xe0\x80\xaf", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "overlong 3-byte 0xe0 0x80 0xaf" },
		{ "\xe0\x80/", "\"\xef\xbf\xbd\xef\xbf\xbd/\"", "truncated 3-byte keeps following ASCII" },
		{ "\xed\xa0\x80", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "surrogate U+D800" },
		{ "\xed\xbf\xbf", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "surrogate U+DFFF" },
		{ "\xf0\x80\x80\xaf", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "overlong 4-byte" },
		{ "\xf4\x90\x80\x80", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "above U+10FFFF" },
		{ "\xf5\x80\x80\x80", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "invalid lead 0xf5" },
		{ "\xff", "\"\xef\xbf\xbd\"", "invalid byte 0xff" },
		{ "\xc2", "\"\xef\xbf\xbd\"", "truncated 2-byte at NUL" },
		{ "\xe2\x82", "\"\xef\xbf\xbd\xef\xbf\xbd\"", "truncated 3-byte at NUL" },
		{ "\xf0\x9f\x98", "\"\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd\"", "truncated 4-byte at NUL" },
		{ "ok\xff\xc3\xa9!", "\"ok\xef\xbf\xbd\xc3\xa9!\"", "recovers immediately into valid UTF-8" },
	};
	char buf[128];
	struct json j;
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		json_init(&j, buf, sizeof(buf));
		json_string(&j, cases[i].in);
		CHECK(!j.failed, cases[i].desc);
		CHECK(strcmp(buf, cases[i].exp) == 0, cases[i].desc);
		CHECK(is_valid_utf8(buf, j.len), "replaced output is valid UTF-8");
	}
}

/* 5. Exact boundaries, sticky failure on truncation, and zero-overrun canary. */
static void
test_bounds_and_sticky_failure(void)
{
	char raw[16];
	struct json j;

	/* NULL / zero-capacity init */
	json_init(NULL, raw, sizeof(raw));
	json_init(&j, NULL, 16);
	CHECK(j.failed && j.len == 0, "NULL buffer fails immediately");
	json_printf(&j, "a");
	json_string(&j, "a");
	CHECK(j.failed && j.len == 0, "writes on NULL buffer remain failed no-ops");

	json_init(&j, raw, 0);
	CHECK(j.failed && j.len == 0, "zero capacity fails immediately");

	/* Capacity 1 holds only NUL */
	memset(raw, 0x5a, sizeof(raw));
	json_init(&j, raw, 1);
	CHECK(!j.failed && j.len == 0 && raw[0] == '\0' && raw[1] == 0x5a,
			"cap=1 initializes empty NUL without overrun");
	json_printf(&j, "x");
	CHECK(j.failed && j.len == 0 && raw[0] == '\0' && raw[1] == 0x5a,
			"cap=1 fails stickily on non-empty printf");

	/* Exact fit vs 1-byte short on json_printf + sticky failure */
	memset(raw, 0x5a, sizeof(raw));
	json_init(&j, raw, 6); /* "hello" + NUL */
	json_printf(&j, "hello");
	CHECK(!j.failed && j.len == 5 && strcmp(raw, "hello") == 0 && raw[6] == 0x5a,
			"exact capacity fit succeeds with canary intact");
	json_printf(&j, "!");
	CHECK(j.failed && j.len == 5 && strcmp(raw, "hello") == 0 && raw[6] == 0x5a,
			"1 byte over triggers sticky failure without modifying prefix or canary");
	json_printf(&j, "%s", "");
	CHECK(j.failed && j.len == 5, "sticky failure stays set on later empty write");

	/* json_string exact fit and 1-byte short rollback on escape & closing quote */
	memset(raw, 0x5a, sizeof(raw));
	json_init(&j, raw, 9); /* "\"a\\u0001\"" = 9 bytes -> needs cap 10 */
	json_printf(&j, ":");
	json_string(&j, "a\x01");
	CHECK(j.failed && j.len == 1 && strcmp(raw, ":") == 0 && raw[9] == 0x5a,
			"truncated json_string rolls back cleanly and sets sticky failed");
	json_printf(&j, "ok");
	CHECK(j.failed && j.len == 1 && strcmp(raw, ":") == 0,
			"subsequent small write ignored after sticky failure");

	/* Exact fit for "\"a\\u0001\"" (9 chars + NUL = cap 10) */
	memset(raw, 0x5a, sizeof(raw));
	json_init(&j, raw, 10);
	json_string(&j, "a\x01");
	CHECK(!j.failed && j.len == 9 && strcmp(raw, "\"a\\u0001\"") == 0 && raw[10] == 0x5a,
			"exact-cap escaped string succeeds with canary intact");

	/* Truncation during U+FFFD replacement rolls back cleanly */
	memset(raw, 0x5a, sizeof(raw));
	json_init(&j, raw, 5); /* "\"\xef\xbf\xbd\"" needs 5 + NUL = 6 */
	json_string(&j, "\xff");
	CHECK(j.failed && j.len == 0 && raw[0] == '\0' && raw[5] == 0x5a,
			"truncated U+FFFD rolls back cleanly");

	/* NULL fmt sets failed */
	{
		const char *null_fmt = NULL;
		json_init(&j, raw, sizeof(raw));
		json_printf(&j, null_fmt);
		CHECK(j.failed && j.len == 0, "NULL fmt sets failed");
	}
}

int
main(void)
{
	test_basic_reply();
	test_escaping();
	test_valid_utf8_preserved();
	test_invalid_utf8_replacement();
	test_bounds_and_sticky_failure();

	printf("tests/ipc/test_json: %d checks, %d failures\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
