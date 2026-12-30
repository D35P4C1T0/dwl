/* Strict C11 tests for [[devices]] parsing via config_parse (A2k). See LICENSE. */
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

static int
parse_copy(const char *src, size_t len, struct runtime_config *out,
		struct config_error *err)
{
	char *buf = malloc(len + 1);
	int rc;

	if (!buf) {
		fprintf(stderr, "FAIL: malloc\n");
		exit(EXIT_FAILURE);
	}
	if (len > 0)
		memcpy(buf, src, len);
	buf[len] = '\0';
	rc = config_parse(buf, len, &DEFAULTS, out, err);
	free(buf);
	return rc;
}

static void
check_fail(const char *name, const char *toml, int expected_line,
		const char *must_a, const char *must_b)
{
	struct runtime_config out = SENTINEL;
	struct config_error err;
	int rc;

	init_error(&err);
	rc = parse_copy(toml, strlen(toml), &out, &err);
	CHECK(rc == 0, "%s: expected failure, got ok (count=%zu)", name, out.devices.count);
	CHECK(out.gaps.inner == SENTINEL.gaps.inner && out.devices.count == 0,
			"%s: out mutated on failure", name);
	CHECK(strcmp(err.path, TEST_PATH) == 0, "%s: error->path modified", name);
	if (expected_line >= 0)
		CHECK(err.line == expected_line, "%s: expected line %d, got %d (%s)",
				name, expected_line, err.line, err.message);
	CHECK(err.message[0] != '\0', "%s: empty message", name);
	if (must_a)
		CHECK(strstr(err.message, must_a) != NULL, "%s: '%s' missing '%s'",
				name, err.message, must_a);
	if (must_b)
		CHECK(strstr(err.message, must_b) != NULL, "%s: '%s' missing '%s'",
				name, err.message, must_b);
}

static void
test_valid_mixed_and_boundaries(void)
{
	const char doc[] =
		"[gaps]\n"
		"outer = 12\n"
		"[[devices]]\n"
		"name = \"*\"\n"
		"layout = \"us_intl-1\"\n"
		"repeat_rate = 0\n"
		"repeat_delay = 5000\n"
		"[[devices]]\n"
		"name = \"Touchpad caf\xc3\xa9\"\n"
		"tap = true\n"
		"natural_scroll = false\n"
		"left_handed = true\n"
		"[[devices]]\n"
		"name = \"Combo-1\"\n"
		"layout = \"de\"\n"
		"repeat_rate = 100\n"
		"repeat_delay = 0\n"
		"tap = false\n";
	struct runtime_config out = SENTINEL;
	struct config_error err;
	char max_name[DEVICE_NAME_MAX];
	char max_layout[DEVICE_LAYOUT_MAX];
	char big[4096];
	int n, i;

	init_error(&err);
	CHECK(parse_copy(doc, sizeof(doc) - 1, &out, &err) == 1,
			"valid mixed devices failed (line=%d msg='%s')", err.line, err.message);
	CHECK(err.line == 0 && err.message[0] == '\0' && strcmp(err.path, TEST_PATH) == 0,
			"error cleared and path preserved");
	CHECK(out.gaps.outer == 12 && out.devices.count == 3, "count == 3");

	CHECK(strcmp(out.devices.items[0].name, "*") == 0
			&& strcmp(out.devices.items[0].layout, "us_intl-1") == 0
			&& out.devices.items[0].repeat_rate == 0
			&& out.devices.items[0].repeat_delay == 5000
			&& out.devices.items[0].tap == -1
			&& out.devices.items[0].natural_scroll == -1
			&& out.devices.items[0].left_handed == -1
			&& out.devices.items[0].line == 5,
			"fallback keyboard profile exact fields and layout line");
	CHECK(strcmp(out.devices.items[1].name, "Touchpad caf\xc3\xa9") == 0
			&& out.devices.items[1].layout[0] == '\0'
			&& out.devices.items[1].repeat_rate == -1
			&& out.devices.items[1].repeat_delay == -1
			&& out.devices.items[1].tap == 1
			&& out.devices.items[1].natural_scroll == 0
			&& out.devices.items[1].left_handed == 1,
			"pointer profile exact fields and omitted keyboard defaults");
	CHECK(strcmp(out.devices.items[2].name, "Combo-1") == 0
			&& strcmp(out.devices.items[2].layout, "de") == 0
			&& out.devices.items[2].repeat_rate == 100
			&& out.devices.items[2].repeat_delay == 0
			&& out.devices.items[2].tap == 0
			&& out.devices.items[2].natural_scroll == -1
			&& out.devices.items[2].left_handed == -1
			&& out.devices.items[2].line == 15,
			"mixed profile exact fields");

	/* Exact max string lengths (127 name, 63 layout) and case-sensitive distinct names */
	memset(max_name, 'n', DEVICE_NAME_MAX - 1);
	max_name[DEVICE_NAME_MAX - 1] = '\0';
	memset(max_layout, 'L', DEVICE_LAYOUT_MAX - 1);
	max_layout[DEVICE_LAYOUT_MAX - 1] = '\0';
	n = snprintf(big, sizeof(big),
			"[[devices]]\nname = \"%s\"\nlayout = \"%s\"\n"
			"[[devices]]\nname = \"Key\"\ntap = true\n"
			"[[devices]]\nname = \"key\"\ntap = false\n",
			max_name, max_layout);
	init_error(&err);
	CHECK(parse_copy(big, (size_t)n, &out, &err) == 1 && out.devices.count == 3
			&& strlen(out.devices.items[0].name) == DEVICE_NAME_MAX - 1
			&& strlen(out.devices.items[0].layout) == DEVICE_LAYOUT_MAX - 1,
			"exact max name/layout lengths and case-sensitive names");

	/* Empty array and exact CONFIG_DEVICES_MAX (16) entries succeed; 17 fails */
	init_error(&err);
	CHECK(parse_copy("devices = []\n", 13, &out, &err) == 1 && out.devices.count == 0,
			"empty devices array valid");

	n = 0;
	for (i = 0; i < CONFIG_DEVICES_MAX; i++)
		n += snprintf(big + n, sizeof(big) - (size_t)n,
				"[[devices]]\nname = \"d%d\"\ntap = true\n", i);
	init_error(&err);
	CHECK(parse_copy(big, (size_t)n, &out, &err) == 1
			&& out.devices.count == CONFIG_DEVICES_MAX,
			"exact 16 device entries accepted");

	n += snprintf(big + n, sizeof(big) - (size_t)n,
			"[[devices]]\nname = \"d16\"\ntap = true\n");
	check_fail("devices_17", big, 49, "16", "[[devices]]");
}

static void
test_invalid_and_nul(void)
{
	char long_name[DEVICE_NAME_MAX + 2];
	char long_layout[DEVICE_LAYOUT_MAX + 2];
	char buf[512];

	/* Structure and types */
	check_fail("devices_table", "[devices]\nname = \"*\"\n", 1, "array", "[[devices]]");
	check_fail("devices_scalar", "devices = 1\n", 1, "array", "[[devices]]");
	check_fail("devices_elem_int", "devices = [1]\n", 1, "tables", "[[devices]]");
	check_fail("missing_name", "[[devices]]\ntap = true\n", 1, "name", "*");
	check_fail("missing_option", "[[devices]]\nname = \"*\"\n", 1, "option", "layout");
	check_fail("unknown_key", "[[devices]]\nname = \"*\"\naccel = 1\n",
			3, "accel", "left_handed");

	/* Duplicate names (exact and fallback) */
	check_fail("dup_name",
			"[[devices]]\nname = \"kb\"\nlayout = \"us\"\n"
			"[[devices]]\nname = \"kb\"\ntap = true\n",
			5, "duplicate", "line 2");
	check_fail("dup_fallback",
			"[[devices]]\nname = \"*\"\ntap = true\n"
			"[[devices]]\nname = \"*\"\nlayout = \"de\"\n",
			5, "duplicate", "line 2");

	/* Name validation */
	check_fail("name_int", "[[devices]]\nname = 42\ntap = true\n", 2, "name", "string");
	check_fail("name_empty", "[[devices]]\nname = \"\"\ntap = true\n", 2, "name", "empty");
	check_fail("name_ctrl", "[[devices]]\nname = \"a\\tb\"\ntap = true\n",
			2, "name", "control");
	check_fail("name_del", "[[devices]]\nname = \"a\\x7fb\"\ntap = true\n",
			2, "name", "DEL");
	check_fail("name_nul", "[[devices]]\nname = \"kb\\u0000x\"\ntap = true\n",
			2, "name", "NUL");
	memset(long_name, 'a', DEVICE_NAME_MAX);
	long_name[DEVICE_NAME_MAX] = '\0';
	snprintf(buf, sizeof(buf), "[[devices]]\nname = \"%s\"\ntap = true\n", long_name);
	check_fail("name_128", buf, 2, "name", "127");

	/* Layout validation */
	check_fail("layout_int", "[[devices]]\nname = \"*\"\nlayout = 1\n", 3, "layout", "string");
	check_fail("layout_empty", "[[devices]]\nname = \"*\"\nlayout = \"\"\n", 3, "layout", "1 to 63");
	check_fail("layout_comma", "[[devices]]\nname = \"*\"\nlayout = \"us,de\"\n",
			3, "layout", "ASCII");
	check_fail("layout_space", "[[devices]]\nname = \"*\"\nlayout = \"us \"\n",
			3, "layout", "ASCII");
	check_fail("layout_utf8", "[[devices]]\nname = \"*\"\nlayout = \"caf\xc3\xa9\"\n",
			3, "layout", "ASCII");
	check_fail("layout_nul", "[[devices]]\nname = \"*\"\nlayout = \"us\\u0000\"\n",
			3, "layout", "NUL");
	memset(long_layout, 'x', DEVICE_LAYOUT_MAX);
	long_layout[DEVICE_LAYOUT_MAX] = '\0';
	snprintf(buf, sizeof(buf), "[[devices]]\nname = \"*\"\nlayout = \"%s\"\n", long_layout);
	check_fail("layout_64", buf, 3, "layout", "1 to 63");

	/* Numeric and boolean options */
	check_fail("rate_neg", "[[devices]]\nname = \"*\"\nrepeat_rate = -1\n",
			3, "repeat_rate", "0 to 100");
	check_fail("rate_101", "[[devices]]\nname = \"*\"\nrepeat_rate = 101\n",
			3, "repeat_rate", "0 to 100");
	check_fail("rate_float", "[[devices]]\nname = \"*\"\nrepeat_rate = 25.0\n",
			3, "repeat_rate", "integer");
	check_fail("delay_neg", "[[devices]]\nname = \"*\"\nrepeat_delay = -1\n",
			3, "repeat_delay", "0 to 5000");
	check_fail("delay_5001", "[[devices]]\nname = \"*\"\nrepeat_delay = 5001\n",
			3, "repeat_delay", "0 to 5000");
	check_fail("delay_str", "[[devices]]\nname = \"*\"\nrepeat_delay = \"600\"\n",
			3, "repeat_delay", "integer");
	check_fail("tap_int", "[[devices]]\nname = \"*\"\ntap = 1\n", 3, "tap", "boolean");
	check_fail("nat_str", "[[devices]]\nname = \"*\"\nnatural_scroll = \"true\"\n",
			3, "natural_scroll", "boolean");
	check_fail("left_int", "[[devices]]\nname = \"*\"\nleft_handed = 0\n",
			3, "left_handed", "boolean");

	/* Escaped NUL in device key */
	check_fail("nul_key", "[[devices]]\nname = \"*\"\n\"tap\\u0000\" = true\n",
			3, "NUL", NULL);
}

static void
test_rollback_and_omission(void)
{
	const char good[] =
		"[gaps]\nouter = 21\n"
		"[[devices]]\nname = \"*\"\nlayout = \"us\"\ntap = true\n";
	const char bad_late[] =
		"[gaps]\nouter = 3\n"
		"[[devices]]\nname = \"*\"\nlayout = \"de\"\n"
		"[[devices]]\nname = \"kb\"\nrepeat_rate = 101\n";
	struct runtime_config active = SENTINEL;
	struct config_error err;

	init_error(&err);
	CHECK(parse_copy(good, sizeof(good) - 1, &active, &err) == 1
			&& active.gaps.outer == 21 && active.devices.count == 1
			&& strcmp(active.devices.items[0].layout, "us") == 0
			&& active.devices.items[0].tap == 1,
			"initial good devices load");

	/* Failed candidate preserves active gaps and devices */
	init_error(&err);
	CHECK(parse_copy(bad_late, sizeof(bad_late) - 1, &active, &err) == 0
			&& err.line == 8 && strcmp(err.path, TEST_PATH) == 0
			&& active.gaps.outer == 21 && active.devices.count == 1
			&& strcmp(active.devices.items[0].layout, "us") == 0
			&& active.devices.items[0].tap == 1,
			"rollback preserves gaps and devices on late error");

	/* Omission restores defaults and clears devices */
	init_error(&err);
	CHECK(parse_copy("[gaps]\ninner = 4\n", 17, &active, &err) == 1
			&& active.gaps.inner == 4 && active.gaps.outer == DEFAULTS.gaps.outer
			&& active.devices.count == 0,
			"omission clears devices and reverts omitted gaps");
}

int
main(void)
{
	test_valid_mixed_and_boundaries();
	test_invalid_and_nul();
	test_rollback_and_omission();
	printf("config devices tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
