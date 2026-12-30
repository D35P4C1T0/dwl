/* Strict TOML parser and validator for runtime [[devices]] (A2k). See LICENSE. */
#include "devices.h"
#include "runtime.h"
#include "../vendor/tomlc17/tomlc17.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define DEVICE_RATE_MAX 100
#define DEVICE_DELAY_MAX 5000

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
parse_name(toml_datum_t val, int fallback_line, char dst[DEVICE_NAME_MAX],
		struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;
	const char *s;
	int len, i;

	if (val.type != TOML_STRING)
		return fail(error, ln, "device name must be a non-empty string or \"*\"");
	s = val.u.str.ptr;
	len = val.u.str.len;
	if (!s || len < 0)
		return fail(error, ln, "device name string is invalid");
	if (memchr(s, '\0', (size_t)len))
		return fail(error, ln, "device name must not contain NUL bytes");
	if (len == 0)
		return fail(error, ln, "device name must not be empty (1 to %d bytes)",
				DEVICE_NAME_MAX - 1);
	if (len >= DEVICE_NAME_MAX)
		return fail(error, ln, "device name exceeds %d byte limit",
				DEVICE_NAME_MAX - 1);
	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c < 0x20 || c == 0x7f)
			return fail(error, ln,
					"device name must not contain ASCII control characters or DEL");
	}
	memcpy(dst, s, (size_t)len);
	dst[len] = '\0';
	return 1;
}

static int
parse_layout(toml_datum_t val, int fallback_line, char dst[DEVICE_LAYOUT_MAX],
		struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;
	const char *s;
	int len, i;

	if (val.type != TOML_STRING)
		return fail(error, ln, "device layout must be an XKB layout identifier string");
	s = val.u.str.ptr;
	len = val.u.str.len;
	if (!s || len < 0)
		return fail(error, ln, "device layout string is invalid");
	if (memchr(s, '\0', (size_t)len))
		return fail(error, ln, "device layout must not contain NUL bytes");
	if (len == 0 || len >= DEVICE_LAYOUT_MAX)
		return fail(error, ln, "device layout must be 1 to %d ASCII characters",
				DEVICE_LAYOUT_MAX - 1);
	for (i = 0; i < len; i++) {
		unsigned char c = (unsigned char)s[i];
		int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '_' || c == '-';
		if (!ok)
			return fail(error, ln,
					"device layout must use only ASCII letters, digits, '_' or '-'");
	}
	memcpy(dst, s, (size_t)len);
	dst[len] = '\0';
	return 1;
}

static int
parse_int_opt(const char *field, toml_datum_t val, int fallback_line, int max,
		int *dst, struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;

	if (val.type != TOML_INT64)
		return fail(error, ln, "device %s must be an integer from 0 to %d", field, max);
	if (val.u.int64 < 0 || val.u.int64 > max)
		return fail(error, ln,
				"device %s value %lld out of range; expected an integer from 0 to %d",
				field, (long long)val.u.int64, max);
	*dst = (int)val.u.int64;
	return 1;
}

static int
parse_bool_opt(const char *field, toml_datum_t val, int fallback_line,
		int *dst, struct config_error *error)
{
	int ln = val.lineno > 0 ? val.lineno : fallback_line;

	if (val.type != TOML_BOOLEAN)
		return fail(error, ln, "device %s must be a boolean (true or false)", field);
	*dst = val.u.boolean ? 1 : 0;
	return 1;
}

static int
parse_device(toml_datum_t elem, int fallback_line, struct device_profile *dev,
		int *name_line_out, struct config_error *error)
{
	int dev_line = elem.lineno > 0 ? elem.lineno : 0;
	int layout_line = 0, name_line = 0, has_name = 0, has_option = 0, j;

	if (elem.type != TOML_TABLE)
		return fail(error, dev_line > 0 ? dev_line : fallback_line,
				"devices entries must be tables; use [[devices]]");
	if (elem.u.tab.size < 0 || (elem.u.tab.size > 0
			&& (!elem.u.tab.key || !elem.u.tab.len || !elem.u.tab.value)))
		return fail(error, dev_line > 0 ? dev_line : fallback_line,
				"invalid device table");

	dev->repeat_rate = -1;
	dev->repeat_delay = -1;
	dev->tap = -1;
	dev->natural_scroll = -1;
	dev->left_handed = -1;

	for (j = 0; j < elem.u.tab.size; j++) {
		const char *key = elem.u.tab.key[j];
		int klen = elem.u.tab.len[j];
		toml_datum_t val = elem.u.tab.value[j];
		int ln = val.lineno > 0 ? val.lineno : (dev_line > 0 ? dev_line : fallback_line);

		if (dev_line == 0 && val.lineno > 0)
			dev_line = val.lineno;
		if (!key || klen < 0 || memchr(key, '\0', (size_t)klen))
			return fail(error, ln, "device key contains NUL byte; use supported device keys");

		if (key_eq(key, klen, "name")) {
			if (!parse_name(val, ln, dev->name, error))
				return 0;
			name_line = ln;
			has_name = 1;
		} else if (key_eq(key, klen, "layout")) {
			if (!parse_layout(val, ln, dev->layout, error))
				return 0;
			layout_line = ln;
			has_option = 1;
		} else if (key_eq(key, klen, "repeat_rate")) {
			if (!parse_int_opt("repeat_rate", val, ln, DEVICE_RATE_MAX,
					&dev->repeat_rate, error))
				return 0;
			has_option = 1;
		} else if (key_eq(key, klen, "repeat_delay")) {
			if (!parse_int_opt("repeat_delay", val, ln, DEVICE_DELAY_MAX,
					&dev->repeat_delay, error))
				return 0;
			has_option = 1;
		} else if (key_eq(key, klen, "tap")) {
			if (!parse_bool_opt("tap", val, ln, &dev->tap, error))
				return 0;
			has_option = 1;
		} else if (key_eq(key, klen, "natural_scroll")) {
			if (!parse_bool_opt("natural_scroll", val, ln, &dev->natural_scroll, error))
				return 0;
			has_option = 1;
		} else if (key_eq(key, klen, "left_handed")) {
			if (!parse_bool_opt("left_handed", val, ln, &dev->left_handed, error))
				return 0;
			has_option = 1;
		} else {
			char shown[40];
			config_format_text(key, klen, shown, sizeof(shown));
			return fail(error, ln, "unknown device key '%s'; use name, layout, "
					"repeat_rate, repeat_delay, tap, natural_scroll or left_handed",
					shown);
		}
	}

	if (!has_name)
		return fail(error, dev_line > 0 ? dev_line : fallback_line,
				"device profile must specify name (device name or \"*\")");
	if (!has_option)
		return fail(error, dev_line > 0 ? dev_line : fallback_line,
				"device profile must specify at least one option (layout, repeat_rate, "
				"repeat_delay, tap, natural_scroll, or left_handed)");

	dev->line = layout_line > 0 ? layout_line : (dev_line > 0 ? dev_line : fallback_line);
	*name_line_out = name_line > 0 ? name_line : dev->line;
	return 1;
}

int
config_devices_parse(const struct toml_datum_t *array, struct device_profiles *out,
		struct config_error *error)
{
	struct device_profiles cand;
	int name_lines[CONFIG_DEVICES_MAX];
	int fallback_line, i;

	if (!array || !out)
		return fail(error, 0, "invalid devices parser arguments");
	fallback_line = array->lineno > 0 ? array->lineno : 0;
	if (array->type != TOML_ARRAY)
		return fail(error, fallback_line,
				"devices must be an array of tables; use [[devices]]");
	if (array->u.arr.size < 0 || (array->u.arr.size > 0 && !array->u.arr.elem))
		return fail(error, fallback_line, "invalid devices array");
	if (array->u.arr.size > CONFIG_DEVICES_MAX) {
		int ln = array->u.arr.elem[CONFIG_DEVICES_MAX].lineno;
		return fail(error, ln > 0 ? ln : fallback_line,
				"devices exceed %d entries; remove extra [[devices]] entries",
				CONFIG_DEVICES_MAX);
	}

	memset(&cand, 0, sizeof(cand));
	for (i = 0; i < array->u.arr.size; i++) {
		size_t k;
		int nline = 0;

		if (!parse_device(array->u.arr.elem[i], fallback_line,
				&cand.items[i], &nline, error))
			return 0;
		for (k = 0; k < cand.count; k++) {
			if (strcmp(cand.items[k].name, cand.items[i].name) == 0) {
				char shown[48];
				config_format_text(cand.items[i].name,
						(int)strlen(cand.items[i].name), shown, sizeof(shown));
				return fail(error, nline,
						"duplicate device profile '%s' (first defined on line %d); "
						"merge options into one [[devices]] entry",
						shown, name_lines[k]);
			}
		}
		name_lines[i] = nline;
		cand.count++;
	}

	*out = cand;
	if (error) {
		error->line = 0;
		error->message[0] = '\0';
	}
	return 1;
}
