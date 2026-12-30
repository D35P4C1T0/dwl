/*
 * Standalone strict C tests for src/config/parse.c (B2d).
 * See LICENSE file for copyright and license details.
 */
#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

static const char TEST_PATH[] = "/private/test/dwl/config.toml";
static const struct runtime_config DEFAULTS = { .gaps = { 6, 8, 1 } };
static const struct runtime_config SENTINEL = { .gaps = { 77, 88, 0 } };

static void
init_error(struct config_error *err)
{
	memset(err, 0, sizeof(*err));
	memcpy(err->path, TEST_PATH, sizeof(TEST_PATH));
	err->line = 999;
	snprintf(err->message, sizeof(err->message), "stale error");
}

/* Parse an exact-sized NUL-terminated heap copy so ASan detects over-reads. */
static int
parse_copy(const char *src, size_t len, const struct runtime_config *defaults,
		struct runtime_config *out, struct config_error *err)
{
	char *buf;
	int rc;

	buf = malloc(len + 1);
	if (!buf) {
		fprintf(stderr, "FAIL: malloc(%zu)\n", len + 1);
		exit(EXIT_FAILURE);
	}
	if (len > 0)
		memcpy(buf, src, len);
	buf[len] = '\0';
	rc = config_parse(buf, len, defaults, out, err);
	free(buf);
	return rc;
}

static void
check_ok(const char *name, const char *toml, size_t len,
		const struct runtime_config *defaults, struct runtime_config expected)
{
	struct runtime_config out = SENTINEL;
	struct config_error err;
	int rc;

	init_error(&err);
	rc = parse_copy(toml, len, defaults, &out, &err);
	CHECK(rc == 1, "%s: expected ok, got failure (line=%d msg='%s')",
			name, err.line, err.message);
	CHECK(out.gaps.inner == expected.gaps.inner && out.gaps.outer == expected.gaps.outer
			&& out.gaps.smart == expected.gaps.smart,
			"%s: expected (%d,%d,%d), got (%d,%d,%d)",
			name, expected.gaps.inner, expected.gaps.outer, expected.gaps.smart,
			out.gaps.inner, out.gaps.outer, out.gaps.smart);
	CHECK(strcmp(err.path, TEST_PATH) == 0, "%s: error->path modified", name);
	CHECK(err.line == 0 && err.message[0] == '\0',
			"%s: error not cleared on success (line=%d msg='%s')",
			name, err.line, err.message);
}

static void
check_fail(const char *name, const char *toml, size_t len,
		int expected_line, const char *must_contain_a,
		const char *must_contain_b)
{
	struct runtime_config out = SENTINEL;
	struct config_error err;
	int rc;

	init_error(&err);
	rc = parse_copy(toml, len, &DEFAULTS, &out, &err);
	CHECK(rc == 0, "%s: expected failure, got ok (%d,%d,%d)",
			name, out.gaps.inner, out.gaps.outer, out.gaps.smart);
	CHECK(out.gaps.inner == SENTINEL.gaps.inner && out.gaps.outer == SENTINEL.gaps.outer
			&& out.gaps.smart == SENTINEL.gaps.smart,
			"%s: out mutated on error", name);
	CHECK(strcmp(err.path, TEST_PATH) == 0, "%s: error->path modified", name);
	if (expected_line >= 0) {
		CHECK(err.line == expected_line,
				"%s: expected line %d, got %d (msg='%s')",
				name, expected_line, err.line, err.message);
	}
	CHECK(err.message[0] != '\0', "%s: empty error message", name);
	if (must_contain_a) {
		CHECK(strstr(err.message, must_contain_a) != NULL,
				"%s: message '%s' missing '%s'",
				name, err.message, must_contain_a);
	}
	if (must_contain_b) {
		CHECK(strstr(err.message, must_contain_b) != NULL,
				"%s: message '%s' missing '%s'",
				name, err.message, must_contain_b);
	}
}

static void
test_valid_and_defaults(void)
{
	const struct runtime_config zero_defaults = { .gaps = { 0, 0, 0 } };
	const char bom_doc[] = "\xEF\xBB\xBF[gaps]\ninner = 12\n";
	const char crlf_doc[] = "[gaps]\r\ninner = 4\r\nouter = 10\r\nsmart = false\r\n";
	const char utf8_comment[] =
		"# \xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E caf\xC3\xA9 \xE2\x80\x94 valid UTF-8\n"
		"[gaps]\n"
		"inner = 14\n";
	struct runtime_config out;
	int rc;

	check_ok("empty", "", 0, &DEFAULTS, DEFAULTS);
	check_ok("empty_zero_defaults", "", 0, &zero_defaults, zero_defaults);
	check_ok("whitespace_and_comments",
			"  \n# only comments\n\t\n# second line\n",
			strlen("  \n# only comments\n\t\n# second line\n"),
			&DEFAULTS, DEFAULTS);
	check_ok("empty_gaps_table", "[gaps]\n", 7, &DEFAULTS, DEFAULTS);

	/* Partial overrides keep defaults for omitted keys */
	check_ok("only_inner", "[gaps]\ninner = 12\n", 18,
			&DEFAULTS, (struct runtime_config){ .gaps = { 12, 8, 1 } });
	check_ok("only_outer", "[gaps]\nouter = 17\n", 18,
			&DEFAULTS, (struct runtime_config){ .gaps = { 6, 17, 1 } });
	check_ok("only_smart_false", "[gaps]\nsmart = false\n", 21,
			&DEFAULTS, (struct runtime_config){ .gaps = { 6, 8, 0 } });
	check_ok("only_smart_true", "[gaps]\nsmart = true\n", 20,
			&zero_defaults, (struct runtime_config){ .gaps = { 0, 0, 1 } });

	/* Full settings via table, dotted keys, and inline table */
	check_ok("full_table",
			"[gaps]\ninner = 10\nouter = 20\nsmart = false\n",
			strlen("[gaps]\ninner = 10\nouter = 20\nsmart = false\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 10, 20, 0 } });
	check_ok("dotted_keys",
			"gaps.inner = 3\ngaps.outer = 19\ngaps.smart = false\n",
			strlen("gaps.inner = 3\ngaps.outer = 19\ngaps.smart = false\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 3, 19, 0 } });
	check_ok("inline_table",
			"gaps = { inner = 5, outer = 9, smart = false }\n",
			strlen("gaps = { inner = 5, outer = 9, smart = false }\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 5, 9, 0 } });
	check_ok("multiline_inline_table",
			"gaps = {\n  inner = 2,\n  outer = 14,\n  smart = false,\n}\n",
			strlen("gaps = {\n  inner = 2,\n  outer = 14,\n  smart = false,\n}\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 2, 14, 0 } });
	check_ok("inline_comments",
			"[gaps] # section comment\ninner = 3 # inner px\nouter = 9 # outer px\n",
			strlen("[gaps] # section comment\ninner = 3 # inner px\nouter = 9 # outer px\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 3, 9, 1 } });
	check_ok("quoted_valid_keys",
			"[\"gaps\"]\n\"inner\" = 7\n'outer' = 11\n\"smart\" = false\n",
			strlen("[\"gaps\"]\n\"inner\" = 7\n'outer' = 11\n\"smart\" = false\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 7, 11, 0 } });

	/* Boundaries and TOML integer forms */
	check_ok("bounds_zero_max",
			"[gaps]\ninner = 0\nouter = 256\nsmart = false\n",
			strlen("[gaps]\ninner = 0\nouter = 256\nsmart = false\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 0, 256, 0 } });
	check_ok("bounds_max_zero",
			"[gaps]\ninner = 256\nouter = 0\nsmart = true\n",
			strlen("[gaps]\ninner = 256\nouter = 0\nsmart = true\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 256, 0, 1 } });
	check_ok("signed_zero_and_bases",
			"[gaps]\ninner = +0\nouter = 0x100\n",
			strlen("[gaps]\ninner = +0\nouter = 0x100\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 0, 256, 1 } });
	check_ok("neg_zero_and_underscore",
			"[gaps]\ninner = -0\nouter = 1_28\n",
			strlen("[gaps]\ninner = -0\nouter = 1_28\n"),
			&DEFAULTS, (struct runtime_config){ .gaps = { 0, 128, 1 } });

	/* BOM, CRLF, valid UTF-8 */
	check_ok("utf8_bom", bom_doc, sizeof(bom_doc) - 1,
			&DEFAULTS, (struct runtime_config){ .gaps = { 12, 8, 1 } });
	check_ok("crlf", crlf_doc, sizeof(crlf_doc) - 1,
			&DEFAULTS, (struct runtime_config){ .gaps = { 4, 10, 0 } });
	check_ok("utf8_comment", utf8_comment, sizeof(utf8_comment) - 1,
			&DEFAULTS, (struct runtime_config){ .gaps = { 14, 8, 1 } });

	/* NULL error pointer is allowed on success */
	out = SENTINEL;
	rc = config_parse("[gaps]\ninner = 2\n", 17, &DEFAULTS, &out, NULL);
	CHECK(rc == 1 && out.gaps.inner == 2 && out.gaps.outer == 8 && out.gaps.smart == 1,
			"NULL error pointer accepted on success");

	/* Exact non-NUL-terminated length slice (no over-read past len) */
	{
		const char raw[] = "[gaps]\ninner = 9\nGARBAGE = ???";
		char *exact = malloc(17);
		if (!exact) {
			fprintf(stderr, "FAIL: malloc(17)\n");
			exit(EXIT_FAILURE);
		}
		memcpy(exact, raw, 17);
		out = SENTINEL;
		rc = config_parse(exact, 17, &DEFAULTS, &out, NULL);
		free(exact);
		CHECK(rc == 1 && out.gaps.inner == 9 && out.gaps.outer == 8 && out.gaps.smart == 1,
				"length-delimited exact heap slice stopped at len");
	}

	/* Empty error->path works cleanly on success and error */
	{
		struct config_error empty_path_err;
		memset(&empty_path_err, 0, sizeof(empty_path_err));
		out = SENTINEL;
		rc = config_parse("[gaps]\ninner = 5\n", 17, &DEFAULTS, &out, &empty_path_err);
		CHECK(rc == 1 && out.gaps.inner == 5 && empty_path_err.path[0] == '\0'
				&& empty_path_err.line == 0 && empty_path_err.message[0] == '\0',
				"empty error->path succeeded cleanly");
		out = SENTINEL;
		rc = config_parse("[gaps]\ninner = -1\n", 18, &DEFAULTS, &out, &empty_path_err);
		CHECK(rc == 0 && out.gaps.inner == SENTINEL.gaps.inner
				&& empty_path_err.path[0] == '\0' && empty_path_err.line == 2
				&& strstr(empty_path_err.message, "gaps.inner") != NULL,
				"empty error->path failed cleanly");
	}
}

static void
test_size_boundaries(void)
{
	char *buf;
	const char tail[] = "\n[gaps]\ninner = 15\n";
	size_t tail_len = sizeof(tail) - 1;
	size_t pad;
	struct runtime_config out = SENTINEL;
	struct config_error err;
	int rc;

	buf = malloc(CONFIG_MAX_BYTES + 2);
	if (!buf) {
		fprintf(stderr, "FAIL: malloc\n");
		exit(EXIT_FAILURE);
	}

	/* Exactly CONFIG_MAX_BYTES valid TOML */
	pad = CONFIG_MAX_BYTES - tail_len;
	buf[0] = '#';
	memset(buf + 1, 'a', pad - 1);
	memcpy(buf + pad, tail, tail_len);
	buf[CONFIG_MAX_BYTES] = '\0';

	init_error(&err);
	rc = config_parse(buf, CONFIG_MAX_BYTES, &DEFAULTS, &out, &err);
	CHECK(rc == 1 && out.gaps.inner == 15 && out.gaps.outer == 8 && out.gaps.smart == 1,
			"exact CONFIG_MAX_BYTES accepted (rc=%d msg='%s')", rc, err.message);

	/* CONFIG_MAX_BYTES + 1 rejected without mutating out */
	buf[CONFIG_MAX_BYTES] = '\n';
	buf[CONFIG_MAX_BYTES + 1] = '\0';
	out = SENTINEL;
	init_error(&err);
	rc = config_parse(buf, CONFIG_MAX_BYTES + 1, &DEFAULTS, &out, &err);
	CHECK(rc == 0 && out.gaps.inner == SENTINEL.gaps.inner && out.gaps.outer == SENTINEL.gaps.outer
			&& out.gaps.smart == SENTINEL.gaps.smart,
			"CONFIG_MAX_BYTES + 1 rejected without mutation");
	CHECK(err.line == 0 && strstr(err.message, "limit") != NULL,
			"oversize error message '%s' (line=%d)", err.message, err.line);
	CHECK(strcmp(err.path, TEST_PATH) == 0, "oversize retained error->path");

	free(buf);
}

static void
test_semantic_errors(void)
{
	/* Unknown top-level keys and sections */
	check_fail("unknown_top_scalar", "foo = 1\n", 8, 1, "foo", "[gaps]");
	check_fail("unknown_top_section", "\n\n[borders]\nwidth = 2\n",
			strlen("\n\n[borders]\nwidth = 2\n"), 3, "borders", "[gaps]");
	check_fail("unknown_dotted_literal_key", "\"gaps.inner\" = 4\n",
			strlen("\"gaps.inner\" = 4\n"), 1, "gaps.inner", "[gaps]");
	check_fail("unknown_empty_key", "\"\" = 1\n", 7, 1, "unknown empty key", "[gaps]");
	check_fail("unknown_empty_gap_key", "[gaps]\n\"\" = 1\n",
			strlen("[gaps]\n\"\" = 1\n"), 2, "unknown empty key", "gaps.inner");
	check_fail("valid_gaps_then_unknown_section",
			"[gaps]\ninner = 4\n[extra]\na = 1\n",
			strlen("[gaps]\ninner = 4\n[extra]\na = 1\n"),
			3, "extra", "[gaps]");

	/* Wrong type for gaps itself */
	check_fail("gaps_int", "gaps = 4\n", 9, 1, "gaps", "table");
	check_fail("gaps_string", "\ngaps = \"none\"\n", 15, 2, "gaps", "string");
	check_fail("gaps_bool", "gaps = true\n", 12, 1, "gaps", "boolean");
	check_fail("gaps_array", "gaps = [1, 2]\n", 14, 1, "gaps", "array");
	check_fail("gaps_array_of_tables", "[[gaps]]\ninner = 4\n",
			strlen("[[gaps]]\ninner = 4\n"), 1, "gaps", "array");

	/* Unknown keys inside [gaps] */
	check_fail("unknown_gap_key", "[gaps]\ninner = 4\nmargin = 10\n",
			strlen("[gaps]\ninner = 4\nmargin = 10\n"),
			3, "gaps.margin", "gaps.inner");
	check_fail("unknown_gap_subtable", "[gaps]\n[gaps.extra]\nx = 1\n",
			strlen("[gaps]\n[gaps.extra]\nx = 1\n"),
			2, "gaps.extra", "gaps.smart");
	check_fail("unknown_gap_quoted_dot", "[gaps]\n\"a.b\" = 1\n",
			strlen("[gaps]\n\"a.b\" = 1\n"),
			2, "gaps.a.b", "gaps.outer");
	check_fail("unknown_gap_case_sensitive", "[gaps]\nInner = 4\n",
			strlen("[gaps]\nInner = 4\n"),
			2, "gaps.Inner", "gaps.inner");

	/* Invalid types for inner / outer / smart */
	check_fail("inner_string", "[gaps]\ninner = \"4\"\n",
			strlen("[gaps]\ninner = \"4\"\n"), 2, "gaps.inner", "integer");
	check_fail("inner_float", "[gaps]\ninner = 4.0\n",
			strlen("[gaps]\ninner = 4.0\n"), 2, "gaps.inner", "float");
	check_fail("inner_nan", "[gaps]\ninner = nan\n",
			strlen("[gaps]\ninner = nan\n"), 2, "gaps.inner", "float");
	check_fail("inner_inf", "[gaps]\ninner = inf\n",
			strlen("[gaps]\ninner = inf\n"), 2, "gaps.inner", "float");
	check_fail("inner_bool", "[gaps]\ninner = true\n",
			strlen("[gaps]\ninner = true\n"), 2, "gaps.inner", "boolean");
	check_fail("inner_array", "[gaps]\ninner = [4]\n",
			strlen("[gaps]\ninner = [4]\n"), 2, "gaps.inner", "array");
	check_fail("inner_table", "[gaps]\ninner = { x = 4 }\n",
			strlen("[gaps]\ninner = { x = 4 }\n"), 2, "gaps.inner", "table");
	check_fail("inner_dotted_subtable", "gaps.inner.x = 4\n",
			strlen("gaps.inner.x = 4\n"), 1, "gaps.inner", "table");
	check_fail("inner_date", "[gaps]\ninner = 2026-01-01\n",
			strlen("[gaps]\ninner = 2026-01-01\n"), 2, "gaps.inner", "date");
	check_fail("outer_float", "[gaps]\n\nouter = 8.5\n",
			strlen("[gaps]\n\nouter = 8.5\n"), 3, "gaps.outer", "float");
	check_fail("outer_string", "[gaps]\nouter = '8'\n",
			strlen("[gaps]\nouter = '8'\n"), 2, "gaps.outer", "string");
	check_fail("smart_int_one", "[gaps]\nsmart = 1\n",
			strlen("[gaps]\nsmart = 1\n"), 2, "gaps.smart", "boolean");
	check_fail("smart_int_zero", "[gaps]\nsmart = 0\n",
			strlen("[gaps]\nsmart = 0\n"), 2, "gaps.smart", "integer");
	check_fail("smart_string", "[gaps]\nsmart = \"true\"\n",
			strlen("[gaps]\nsmart = \"true\"\n"), 2, "gaps.smart", "string");
	check_fail("smart_array", "[gaps]\nsmart = [true]\n",
			strlen("[gaps]\nsmart = [true]\n"), 2, "gaps.smart", "array");

	/* Range errors */
	check_fail("inner_neg_one", "[gaps]\ninner = -1\n",
			strlen("[gaps]\ninner = -1\n"), 2, "gaps.inner", "0 to 256");
	check_fail("inner_257", "[gaps]\ninner = 257\n",
			strlen("[gaps]\ninner = 257\n"), 2, "gaps.inner", "257");
	check_fail("outer_neg_one", "[gaps]\ninner = 4\nouter = -1\n",
			strlen("[gaps]\ninner = 4\nouter = -1\n"), 3, "gaps.outer", "-1");
	check_fail("outer_257", "[gaps]\nouter = 257\n",
			strlen("[gaps]\nouter = 257\n"), 2, "gaps.outer", "0 to 256");
	check_fail("multiline_inline_outer_range",
			"gaps = {\n  inner = 4,\n  outer = 300,\n}\n",
			strlen("gaps = {\n  inner = 4,\n  outer = 300,\n}\n"),
			3, "gaps.outer", "0 to 256");
	check_fail("inner_int64_max", "[gaps]\ninner = 9223372036854775807\n",
			strlen("[gaps]\ninner = 9223372036854775807\n"),
			2, "gaps.inner", "out of range");
	check_fail("outer_int64_min", "[gaps]\nouter = -9223372036854775808\n",
			strlen("[gaps]\nouter = -9223372036854775808\n"),
			2, "gaps.outer", "out of range");

	/* Long and control-char unknown keys are sanitized safely */
	check_fail("unknown_long_key",
			"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = 1\n",
			strlen("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = 1\n"),
			1, "...", "[gaps]");
	check_fail("unknown_long_utf8_key",
			"\"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\" = 1\n",
			strlen("\"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"
			"\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\" = 1\n"),
			1, "...", "[gaps]");
	check_fail("unknown_ctrl_key",
			"\"bad\\nkey\\tname\" = 1\n",
			strlen("\"bad\\nkey\\tname\" = 1\n"),
			1, "bad?key?name", "[gaps]");
}

static void
test_syntax_duplicate_utf8_and_nul(void)
{
	const char bad_utf8_comment[] = "[gaps]\n# bad \xFF byte\ninner = 4\n";
	const char overlong_utf8[] = "# \xC0\xAF\n[gaps]\ninner = 4\n";
	const char surrogate_utf8[] = "[gaps]\ninner = 4\n# \xED\xA0\x80\n";
	const char raw_nul_line1[] = "[gaps]\0\ninner = 4\n";
	const char raw_nul_line3[] = "[gaps]\ninner = 4\nouter\0 = 8\n";

	/* Syntax errors preserve parser messages and extract line numbers */
	check_fail("missing_value", "[gaps]\ninner =\n",
			strlen("[gaps]\ninner =\n"), 2, "missing value", NULL);
	check_fail("missing_eq", "[gaps]\ninner 4\n",
			strlen("[gaps]\ninner 4\n"), 2, "=", NULL);
	check_fail("unclosed_header", "[gaps\ninner = 4\n",
			strlen("[gaps\ninner = 4\n"), 1, "bracket", NULL);
	check_fail("unterminated_string_eof", "[gaps]\ninner = \"abc",
			strlen("[gaps]\ninner = \"abc"), 2, "unterminated", NULL);
	check_fail("newline_in_basic_string", "[gaps]\ninner = \"abc\n",
			strlen("[gaps]\ninner = \"abc\n"), 3, "invalid char in string", NULL);
	check_fail("int64_overflow", "[gaps]\ninner = 99999999999999999999\n",
			strlen("[gaps]\ninner = 99999999999999999999\n"),
			2, "integer", NULL);

	/* Duplicate keys and duplicate/extended tables */
	check_fail("dup_key_table", "[gaps]\ninner = 4\ninner = 8\n",
			strlen("[gaps]\ninner = 4\ninner = 8\n"), 3, "duplicate", NULL);
	check_fail("dup_key_quoted", "[gaps]\ninner = 4\n\"inner\" = 8\n",
			strlen("[gaps]\ninner = 4\n\"inner\" = 8\n"), 3, "duplicate", NULL);
	check_fail("dup_key_dotted", "gaps.inner = 4\ngaps.inner = 8\n",
			strlen("gaps.inner = 4\ngaps.inner = 8\n"), 2, "duplicate", NULL);
	check_fail("dup_key_inline", "gaps = { inner = 4, inner = 8 }\n",
			strlen("gaps = { inner = 4, inner = 8 }\n"), 1, "duplicate", NULL);
	check_fail("dup_table", "[gaps]\ninner = 4\n[gaps]\nouter = 8\n",
			strlen("[gaps]\ninner = 4\n[gaps]\nouter = 8\n"),
			3, "table", NULL);
	check_fail("extend_dotted_table", "gaps.inner = 4\n[gaps]\nouter = 8\n",
			strlen("gaps.inner = 4\n[gaps]\nouter = 8\n"),
			2, "table", NULL);
	check_fail("extend_inline_table", "gaps = { inner = 4 }\ngaps.outer = 8\n",
			strlen("gaps = { inner = 4 }\ngaps.outer = 8\n"),
			2, "inline", NULL);

	/* UTF-8 validation enabled */
	check_fail("invalid_utf8_comment", bad_utf8_comment,
			sizeof(bad_utf8_comment) - 1, 2, "UTF8", NULL);
	check_fail("invalid_utf8_overlong", overlong_utf8,
			sizeof(overlong_utf8) - 1, 1, "UTF8", NULL);
	check_fail("invalid_utf8_surrogate", surrogate_utf8,
			sizeof(surrogate_utf8) - 1, 3, "UTF8", NULL);
	check_fail("invalid_escaped_surrogate_key",
			"[gaps]\n\"\\uD800\" = 1\n",
			strlen("[gaps]\n\"\\uD800\" = 1\n"), 2, "unicode", NULL);
	check_fail("invalid_escaped_surrogate_value",
			"[gaps]\ninner = \"\\uD800\"\n",
			strlen("[gaps]\ninner = \"\\uD800\"\n"), 2, "UTF8", NULL);

	/* Raw embedded NUL in input buffer */
	check_fail("raw_nul_line1", raw_nul_line1, sizeof(raw_nul_line1) - 1,
			1, "NUL", NULL);
	check_fail("raw_nul_line3", raw_nul_line3, sizeof(raw_nul_line3) - 1,
			3, "NUL", NULL);

	/* Ambiguous escaped NUL keys (TOML allows \u0000 / \x00 in quoted keys) */
	check_fail("nul_key_top_gaps_suffix",
			"[\"gaps\\u0000\"]\ninner = 4\n",
			strlen("[\"gaps\\u0000\"]\ninner = 4\n"), 1, "NUL", "[gaps]");
	check_fail("nul_key_top_gaps_extra",
			"\"gaps\\x00extra\" = { inner = 4 }\n",
			strlen("\"gaps\\x00extra\" = { inner = 4 }\n"), 1, "NUL", "[gaps]");
	check_fail("nul_key_top_only_nul",
			"\"\\u0000\" = 1\n",
			strlen("\"\\u0000\" = 1\n"), 1, "NUL", "[gaps]");
	check_fail("nul_key_gaps_inner_suffix",
			"[gaps]\n\"inner\\u0000\" = 4\n",
			strlen("[gaps]\n\"inner\\u0000\" = 4\n"), 2, "NUL", "gaps.inner");
	check_fail("nul_key_gaps_inner_extra",
			"[gaps]\ninner = 4\n\"inner\\u0000x\" = 8\n",
			strlen("[gaps]\ninner = 4\n\"inner\\u0000x\" = 8\n"),
			3, "NUL", "gaps.inner");
	check_fail("nul_key_gaps_outer_hex",
			"[gaps]\n\"outer\\x00\" = 8\n",
			strlen("[gaps]\n\"outer\\x00\" = 8\n"), 2, "NUL", "gaps.outer");
	check_fail("nul_key_gaps_smart_U",
			"[gaps]\n\"smart\\U00000000\" = false\n",
			strlen("[gaps]\n\"smart\\U00000000\" = false\n"),
			2, "NUL", "gaps.smart");
}

static void
test_rollback_aliasing_and_repeated_calls(void)
{
	struct runtime_config active = DEFAULTS;
	struct config_error err;
	int i;
	int rc;

	/* 1. Initial load overrides all fields */
	init_error(&err);
	rc = config_parse("[gaps]\ninner = 20\nouter = 30\nsmart = false\n",
			strlen("[gaps]\ninner = 20\nouter = 30\nsmart = false\n"),
			&DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.gaps.inner == 20 && active.gaps.outer == 30
			&& active.gaps.smart == 0,
			"initial load sets (20,30,0)");

	/* 2. Failed reload with partial valid keys before an error preserves active */
	init_error(&err);
	rc = config_parse("[gaps]\ninner = 1\nouter = 999\n",
			strlen("[gaps]\ninner = 1\nouter = 999\n"),
			&DEFAULTS, &active, &err);
	CHECK(rc == 0 && active.gaps.inner == 20 && active.gaps.outer == 30
			&& active.gaps.smart == 0,
			"failed reload rolled back completely");
	CHECK(err.line == 3 && strstr(err.message, "gaps.outer") != NULL,
			"failed reload reported line 3 and field");

	/* 3. Reload with omitted keys resets omitted keys to compiled defaults */
	init_error(&err);
	rc = config_parse("[gaps]\nouter = 17\n", strlen("[gaps]\nouter = 17\n"),
			&DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.gaps.inner == DEFAULTS.gaps.inner && active.gaps.outer == 17
			&& active.gaps.smart == DEFAULTS.gaps.smart,
			"omitted keys reverted to compiled defaults");

	/* 4. Reload with empty file reverts everything to defaults */
	init_error(&err);
	rc = config_parse("", 0, &DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.gaps.inner == DEFAULTS.gaps.inner
			&& active.gaps.outer == DEFAULTS.gaps.outer && active.gaps.smart == DEFAULTS.gaps.smart,
			"empty reload reverted all fields to defaults");

	/* 5. Aliasing defaults == out works safely on both success and failure */
	active = (struct runtime_config){ .gaps = { 11, 22, 0 } };
	init_error(&err);
	rc = config_parse("[gaps]\ninner = 5\nouter = -5\n",
			strlen("[gaps]\ninner = 5\nouter = -5\n"),
			&active, &active, &err);
	CHECK(rc == 0 && active.gaps.inner == 11 && active.gaps.outer == 22
			&& active.gaps.smart == 0,
			"aliased defaults==out preserved on error");

	init_error(&err);
	rc = config_parse("[gaps]\ninner = 5\n", strlen("[gaps]\ninner = 5\n"),
			&active, &active, &err);
	CHECK(rc == 1 && active.gaps.inner == 5 && active.gaps.outer == 22
			&& active.gaps.smart == 0,
			"aliased defaults==out updated cleanly on success");

	/* 6. NULL argument checks */
	active = SENTINEL;
	init_error(&err);
	CHECK(config_parse(NULL, 0, &DEFAULTS, &active, &err) == 0
			&& active.gaps.inner == SENTINEL.gaps.inner && err.line == 0
			&& err.message[0] != '\0' && strcmp(err.path, TEST_PATH) == 0,
			"NULL buf rejected without mutation");

	init_error(&err);
	CHECK(config_parse("", 0, NULL, &active, &err) == 0
			&& active.gaps.inner == SENTINEL.gaps.inner && err.line == 0
			&& err.message[0] != '\0' && strcmp(err.path, TEST_PATH) == 0,
			"NULL defaults rejected without mutation");

	init_error(&err);
	CHECK(config_parse("", 0, &DEFAULTS, NULL, &err) == 0
			&& err.line == 0 && err.message[0] != '\0'
			&& strcmp(err.path, TEST_PATH) == 0,
			"NULL out rejected cleanly");

	CHECK(config_parse("[gaps]\ninner = -1\n", 18, &DEFAULTS, &active, NULL) == 0
			&& active.gaps.inner == SENTINEL.gaps.inner,
			"NULL error pointer safe on failure");

	/* 7. Repeated alternating valid and invalid calls (leak / state check) */
	active = DEFAULTS;
	for (i = 0; i < 64; i++) {
		char doc[128];
		int n;

		n = snprintf(doc, sizeof(doc),
				"[gaps]\ninner = %d\nouter = %d\nsmart = %s\n",
				i, 256 - i, (i & 1) ? "true" : "false");
		init_error(&err);
		rc = config_parse(doc, (size_t)n, &DEFAULTS, &active, &err);
		CHECK(rc == 1 && active.gaps.inner == i && active.gaps.outer == 256 - i
				&& active.gaps.smart == (i & 1),
				"repeated valid[%d] failed", i);

		n = snprintf(doc, sizeof(doc),
				"[gaps]\ninner = %d\nouter = %d\n", i + 1, 257 + i);
		init_error(&err);
		rc = config_parse(doc, (size_t)n, &DEFAULTS, &active, &err);
		CHECK(rc == 0 && active.gaps.inner == i && active.gaps.outer == 256 - i
				&& active.gaps.smart == (i & 1) && err.line == 3,
				"repeated invalid[%d] mutated state or wrong line", i);
	}
}

static void
test_bindings(void)
{
	static const char *const names[] = {
		"previous", "togglegaps", "focus-left", "focus-right", "focus-up",
		"focus-down", "swap-left", "swap-right", "swap-up", "swap-down"
	};
	const char bad[] = "[gaps]\nouter=1\n[bindings]\n\"Alt+j\"='spawn'\n";
	struct runtime_config active = SENTINEL;
	struct config_error err;
	char doc[128];
	size_t i;

	init_error(&err);
	for (i = 0; i < sizeof(names) / sizeof(*names); i++) {
		snprintf(doc, sizeof(doc), "[gaps]\nouter=23\n[bindings]\n\"Super+CTRL+J\"='%s'\n",
				names[i]);
		CHECK(parse_copy(doc, strlen(doc), &DEFAULTS, &active, &err)
				&& active.gaps.outer == 23 && active.bindings.count == 1
				&& active.bindings.items[0].chord.mods == (BIND_SUPER | BIND_CTRL)
				&& !strcmp(active.bindings.items[0].chord.key, "j")
				&& !strcmp(config_action_name(active.bindings.items[0].action), names[i]),
				"owned shortcut for %s", names[i]);
	}
	CHECK(!config_parse(bad, sizeof(bad) - 1, &DEFAULTS, &active, &err)
			&& err.line == 4 && !strcmp(err.path, TEST_PATH)
			&& active.gaps.outer == 23 && active.bindings.count == 1
			&& active.bindings.items[0].action == BIND_SWAP_DOWN,
			"invalid action preserves both sections");
	CHECK(config_parse("", 0, &DEFAULTS, &active, &err)
			&& active.gaps.outer == DEFAULTS.gaps.outer && !active.bindings.count,
			"omission restores defaults");
}

static void
test_rules_and_colors(void)
{
	const char valid_doc[] =
		"[gaps]\n"
		"outer = 14\n"
		"[bindings]\n"
		"\"Alt+j\" = \"previous\"\n"
		"[[rules]]\n"
		"app_id = \"foot\"\n"
		"border_color = \"#AbCdEf\"\n"
		"[[rules]]\n"
		"title = \"Build\"\n"
		"focus_color = \"#09AF5C\"\n"
		"[[rules]]\n"
		"app_id = \"foot\"\n"
		"role = \"toplevel\"\n"
		"output = \"HEADLESS-1\"\n"
		"floating = true\n"
		"tags = 5\n"
		"move_to = \"DP-1\"\n"
		"border_color = \"#000000\"\n"
		"focus_color = \"#FFFFFF\"\n";
	const char bad_rollback[] =
		"[gaps]\n"
		"outer = 2\n"
		"[[rules]]\n"
		"app_id = \"foot\"\n"
		"border_color = \"#112233\"\n"
		"[[rules]]\n"
		"app_id = \"foot\"\n"
		"focus_color = \"#112233ff\"\n";
	struct runtime_config active = SENTINEL;
	struct config_error err;
	int rc;

	/* Style-only, mixed placement+style, canonicalization and owned copies */
	init_error(&err);
	rc = parse_copy(valid_doc, sizeof(valid_doc) - 1, &DEFAULTS, &active, &err);
	CHECK(rc == 1 && err.line == 0 && err.message[0] == '\0'
			&& strcmp(err.path, TEST_PATH) == 0,
			"valid mixed/style rules failed (line=%d msg='%s')", err.line, err.message);
	CHECK(active.gaps.outer == 14 && active.bindings.count == 1
			&& active.rules.count == 3,
			"mixed config sections loaded cleanly");
	CHECK(strcmp(active.rules.items[0].app_id, "foot") == 0
			&& active.rules.items[0].floating == -1
			&& active.rules.items[0].tags == 0
			&& active.rules.items[0].move_to[0] == '\0'
			&& strcmp(active.rules.items[0].border_color, "#abcdef") == 0
			&& active.rules.items[0].focus_color[0] == '\0',
			"style-only border_color normalized and placement omitted");
	CHECK(strcmp(active.rules.items[1].title, "Build") == 0
			&& active.rules.items[1].floating == -1
			&& active.rules.items[1].border_color[0] == '\0'
			&& strcmp(active.rules.items[1].focus_color, "#09af5c") == 0,
			"style-only focus_color normalized");
	CHECK(strcmp(active.rules.items[2].app_id, "foot") == 0
			&& strcmp(active.rules.items[2].role, "toplevel") == 0
			&& strcmp(active.rules.items[2].output, "HEADLESS-1") == 0
			&& active.rules.items[2].floating == 1
			&& active.rules.items[2].tags == 5
			&& strcmp(active.rules.items[2].move_to, "DP-1") == 0
			&& strcmp(active.rules.items[2].border_color, "#000000") == 0
			&& strcmp(active.rules.items[2].focus_color, "#ffffff") == 0,
			"mixed rule fields and lowercase hex colors copied");

	/* Rollback preserves active gaps, bindings, and rules on late color failure */
	init_error(&err);
	rc = parse_copy(bad_rollback, sizeof(bad_rollback) - 1, &DEFAULTS, &active, &err);
	CHECK(rc == 0 && err.line == 8 && strcmp(err.path, TEST_PATH) == 0
			&& strstr(err.message, "focus_color") != NULL
			&& strstr(err.message, "#RRGGBB") != NULL,
			"late alpha color rejected at line 8 (line=%d msg='%s')", err.line, err.message);
	CHECK(active.gaps.outer == 14 && active.bindings.count == 1
			&& active.rules.count == 3
			&& strcmp(active.rules.items[0].border_color, "#abcdef") == 0
			&& strcmp(active.rules.items[2].focus_color, "#ffffff") == 0,
			"rollback preserved all active sections and rule colors");

	/* Omission: placement-only rule clears colors; empty array and omission clear rules */
	init_error(&err);
	rc = parse_copy("[[rules]]\napp_id = \"foot\"\nfloating = false\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfloating = false\n"),
			&DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.rules.count == 1 && active.rules.items[0].floating == 0
			&& active.rules.items[0].border_color[0] == '\0'
			&& active.rules.items[0].focus_color[0] == '\0',
			"placement-only rule leaves color overrides empty");
	rc = parse_copy("rules = []\n", 11, &DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.rules.count == 0, "empty rules array clears active rules");
	rc = parse_copy(valid_doc, sizeof(valid_doc) - 1, &DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.rules.count == 3, "reload repopulates rules");
	rc = parse_copy("", 0, &DEFAULTS, &active, &err);
	CHECK(rc == 1 && active.rules.count == 0 && active.bindings.count == 0
			&& active.gaps.outer == DEFAULTS.gaps.outer,
			"omission restores defaults and clears rules");

	/* Invalid color values, types, NUL bytes, and updated diagnostics */
	check_fail("color_int_type",
			"[[rules]]\napp_id = \"foot\"\nborder_color = 0x112233\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = 0x112233\n"),
			3, "border_color", "#RRGGBB");
	check_fail("color_bool_type",
			"[[rules]]\napp_id = \"foot\"\nfocus_color = true\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfocus_color = true\n"),
			3, "focus_color", "#RRGGBB");
	check_fail("color_empty",
			"[[rules]]\napp_id = \"foot\"\nborder_color = \"\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = \"\"\n"),
			3, "border_color", "#RRGGBB");
	check_fail("color_missing_hash",
			"[[rules]]\napp_id = \"foot\"\nborder_color = \"112233\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = \"112233\"\n"),
			3, "border_color", "#RRGGBB");
	check_fail("color_short_rgb",
			"[[rules]]\napp_id = \"foot\"\nfocus_color = \"#abc\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfocus_color = \"#abc\"\n"),
			3, "focus_color", "#RRGGBB");
	check_fail("color_alpha_rgba",
			"[[rules]]\napp_id = \"foot\"\nborder_color = \"#112233ff\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = \"#112233ff\"\n"),
			3, "border_color", "#RRGGBB");
	check_fail("color_whitespace",
			"[[rules]]\napp_id = \"foot\"\nfocus_color = \" #112233\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfocus_color = \" #112233\"\n"),
			3, "focus_color", "#RRGGBB");
	check_fail("color_nonhex_g",
			"[[rules]]\napp_id = \"foot\"\nborder_color = \"#12345g\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = \"#12345g\"\n"),
			3, "border_color", "#RRGGBB");
	check_fail("color_nonhex_G",
			"[[rules]]\napp_id = \"foot\"\nfocus_color = \"#12345G\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfocus_color = \"#12345G\"\n"),
			3, "focus_color", "#RRGGBB");
	check_fail("color_escaped_nul_end",
			"[[rules]]\napp_id = \"foot\"\nborder_color = \"#112233\\u0000\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nborder_color = \"#112233\\u0000\"\n"),
			3, "border_color", "NUL");
	check_fail("color_escaped_nul_mid",
			"[[rules]]\napp_id = \"foot\"\nfocus_color = \"#11\\x00223\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\nfocus_color = \"#11\\x00223\"\n"),
			3, "focus_color", "NUL");
	check_fail("color_escaped_nul_key",
			"[[rules]]\napp_id = \"foot\"\n\"border_color\\u0000\" = \"#112233\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\n\"border_color\\u0000\" = \"#112233\"\n"),
			3, "NUL", NULL);
	check_fail("color_without_matcher",
			"[[rules]]\nborder_color = \"#112233\"\n",
			strlen("[[rules]]\nborder_color = \"#112233\"\n"),
			1, "matcher", NULL);
	check_fail("rule_missing_action_diag",
			"[[rules]]\napp_id = \"foot\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\n"),
			1, "border_color", "focus_color");
	check_fail("rule_unknown_key_diag",
			"[[rules]]\napp_id = \"foot\"\ncolor = \"#112233\"\n",
			strlen("[[rules]]\napp_id = \"foot\"\ncolor = \"#112233\"\n"),
			3, "border_color", "focus_color");
}

int
main(void)
{
	test_bindings();
	test_rules_and_colors();
	test_valid_and_defaults();
	test_size_boundaries();
	test_semantic_errors();
	test_syntax_duplicate_utf8_and_nul();
	test_rollback_aliasing_and_repeated_calls();

	printf("config parse tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
