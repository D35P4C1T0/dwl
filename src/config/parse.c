/*
 * Strict TOML parser and schema validator for runtime settings (B2d).
 * See LICENSE file for copyright and license details.
 */
#include "runtime.h"
#include "../vendor/tomlc17/tomlc17.h"

#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(fmt_idx, arg_idx) \
	__attribute__((format(printf, fmt_idx, arg_idx)))
#else
#define PRINTF_LIKE(fmt_idx, arg_idx)
#endif

static void PRINTF_LIKE(3, 4)
set_error(struct config_error *error, int line, const char *fmt, ...)
{
	va_list ap;

	if (!error)
		return;

	error->line = line > 0 ? line : 0;
	va_start(ap, fmt);
	vsnprintf(error->message, sizeof(error->message), fmt, ap);
	va_end(ap);
}

static void
clear_error(struct config_error *error)
{
	if (!error)
		return;

	error->line = 0;
	error->message[0] = '\0';
}

static void
ensure_utf8_option(void)
{
	static int configured = 0;

	if (!configured) {
		toml_option_t opt = toml_default_option();
		opt.check_utf8 = true;
		toml_set_option(opt);
		configured = 1;
	}
}

static const char *
type_name(toml_type_t type)
{
	switch (type) {
	case TOML_STRING:
		return "string";
	case TOML_INT64:
		return "integer";
	case TOML_FP64:
		return "float";
	case TOML_BOOLEAN:
		return "boolean";
	case TOML_DATE:
		return "date";
	case TOML_TIME:
		return "time";
	case TOML_DATETIME:
	case TOML_DATETIMETZ:
		return "datetime";
	case TOML_ARRAY:
		return "array";
	case TOML_TABLE:
		return "table";
	case TOML_UNKNOWN:
	default:
		return "unknown";
	}
}

static int
datum_line(toml_datum_t d)
{
	return d.lineno > 0 ? d.lineno : 0;
}

static int
key_has_nul(const char *key, int klen)
{
	return !key || klen < 0 || memchr(key, '\0', (size_t)klen) != NULL;
}

static int
key_eq(const char *key, int klen, const char *lit)
{
	size_t n = strlen(lit);

	return key && klen >= 0 && (size_t)klen == n && memcmp(key, lit, n) == 0;
}

/*
 * Format a validated (NUL-free) string for diagnostics, replacing control bytes
 * and truncating cleanly on UTF-8 codepoint boundaries if overly long.
 */
void
config_format_text(const char *key, int klen, char *dst, size_t cap)
{
	size_t out = 0;
	size_t limit;
	int truncated = 0;
	int i;

	if (cap == 0)
		return;
	if (!key || klen <= 0) {
		dst[0] = '\0';
		return;
	}

	limit = cap > 4 ? cap - 4 : cap - 1;
	for (i = 0; i < klen; i++) {
		unsigned char c = (unsigned char)key[i];

		if (out >= cap - 1) {
			truncated = 1;
			break;
		}
		if (c < 0x20 || c == 0x7f)
			dst[out++] = '?';
		else
			dst[out++] = (char)c;
	}

	if (truncated && cap > 4) {
		if (out > limit)
			out = limit;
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
parse_positive_int(const char *s, const char **endp, int *out)
{
	const char *p = s;
	int val = 0;

	if (!p || *p < '0' || *p > '9')
		return 0;

	while (*p >= '0' && *p <= '9') {
		int digit = *p - '0';
		if (val > (INT_MAX - digit) / 10)
			return 0;
		val = val * 10 + digit;
		p++;
	}

	if (val <= 0)
		return 0;

	if (endp)
		*endp = p;
	*out = val;
	return 1;
}

static int
extract_trailing_line(const char *msg, const char *marker)
{
	size_t mlen = strlen(marker);
	const char *found = NULL;
	const char *p = msg;
	const char *end = NULL;
	int parsed = 0;

	while ((p = strstr(p, marker)) != NULL) {
		found = p;
		p += mlen;
	}
	if (!found)
		return 0;

	if (!parse_positive_int(found + mlen, &end, &parsed) || *end != '\0')
		return 0;
	return parsed;
}

/*
 * Preserve tomlc17 syntax/parse messages while extracting any reported line
 * number into error->line. Handles "(line N) msg", "... on line N", and
 * "... near line N".
 */
static void
report_syntax_error(const char *errmsg, struct config_error *error)
{
	char clean[sizeof(error->message)];
	const char *msg;
	size_t len = 0;
	size_t i;
	int line = 0;

	if (!error)
		return;

	if (errmsg) {
		for (i = 0; errmsg[i] != '\0' && len + 1 < sizeof(clean); i++) {
			unsigned char c = (unsigned char)errmsg[i];
			if (c == '\r' || c == '\n')
				clean[len++] = ' ';
			else if (c < 0x20 || c == 0x7f)
				clean[len++] = '?';
			else
				clean[len++] = (char)c;
		}
	}
	while (len > 0 && (clean[len - 1] == ' ' || clean[len - 1] == '\t'))
		len--;
	clean[len] = '\0';

	if (len == 0) {
		set_error(error, 0, "invalid TOML syntax");
		return;
	}

	msg = clean;
	if (strncmp(clean, "(line ", 6) == 0) {
		const char *p = NULL;
		int parsed = 0;

		if (parse_positive_int(clean + 6, &p, &parsed) && *p == ')') {
			line = parsed;
			p++;
			if (*p == ' ')
				p++;
			if (*p != '\0')
				msg = p;
		}
	}
	if (line == 0)
		line = extract_trailing_line(clean, " on line ");
	if (line == 0)
		line = extract_trailing_line(clean, " near line ");

	set_error(error, line, "%s", msg);
}

static int
validate_gap_int(const char *field, toml_datum_t val, int *dest,
		struct config_error *error)
{
	if (val.type != TOML_INT64) {
		set_error(error, datum_line(val),
				"%s must be an integer between 0 and %d (got %s)",
				field, CONFIG_GAP_MAX, type_name(val.type));
		return 0;
	}
	if (val.u.int64 < 0 || val.u.int64 > CONFIG_GAP_MAX) {
		set_error(error, datum_line(val),
				"%s value %lld out of range; expected an integer from 0 to %d",
				field, (long long)val.u.int64, CONFIG_GAP_MAX);
		return 0;
	}
	*dest = (int)val.u.int64;
	return 1;
}

static int
validate_gap_bool(const char *field, toml_datum_t val, int *dest,
		struct config_error *error)
{
	if (val.type != TOML_BOOLEAN) {
		set_error(error, datum_line(val),
				"%s must be a boolean (true or false, got %s)",
				field, type_name(val.type));
		return 0;
	}
	*dest = val.u.boolean ? 1 : 0;
	return 1;
}

static int
validate_gaps_table(toml_datum_t tab, struct gap_config *candidate,
		struct config_error *error)
{
	int i;

	for (i = 0; i < tab.u.tab.size; i++) {
		const char *key = tab.u.tab.key[i];
		int klen = tab.u.tab.len[i];
		toml_datum_t val = tab.u.tab.value[i];

		if (key_has_nul(key, klen)) {
			set_error(error, datum_line(val),
					"gaps key contains NUL byte; allowed keys are gaps.inner, gaps.outer, and gaps.smart");
			return 0;
		}
		if (key_eq(key, klen, "inner")) {
			if (!validate_gap_int("gaps.inner", val, &candidate->inner, error))
				return 0;
		} else if (key_eq(key, klen, "outer")) {
			if (!validate_gap_int("gaps.outer", val, &candidate->outer, error))
				return 0;
		} else if (key_eq(key, klen, "smart")) {
			if (!validate_gap_bool("gaps.smart", val, &candidate->smart, error))
				return 0;
		} else if (klen == 0) {
			set_error(error, datum_line(val),
					"unknown empty key in [gaps]; allowed keys are gaps.inner, gaps.outer, and gaps.smart");
			return 0;
		} else {
			char shown[48];
			config_format_text(key, klen, shown, sizeof(shown));
			set_error(error, datum_line(val),
					"unknown key 'gaps.%s'; allowed keys are gaps.inner, gaps.outer, and gaps.smart",
					shown);
			return 0;
		}
	}

	return 1;
}

static int
validate_root(toml_datum_t toptab, struct runtime_config *candidate,
		struct config_error *error)
{
	int i;

	if (toptab.type != TOML_TABLE) {
		set_error(error, 0, "configuration root must be a table");
		return 0;
	}

	for (i = 0; i < toptab.u.tab.size; i++) {
		const char *key = toptab.u.tab.key[i];
		int klen = toptab.u.tab.len[i];
		toml_datum_t val = toptab.u.tab.value[i];

		if (key_has_nul(key, klen)) {
			set_error(error, datum_line(val),
					"key contains NUL byte; use [gaps], [bindings], [[rules]] or [[devices]]");
			return 0;
		}
		if (key_eq(key, klen, "devices")) {
			if (!config_devices_parse(&val, &candidate->devices, error))
				return 0;
		} else if (key_eq(key, klen, "rules")) {
			if (!config_rules_parse(&val, &candidate->rules, error))
				return 0;
		} else if (key_eq(key, klen, "bindings")) {
			if (!config_bindings_parse(&val, &candidate->bindings, error))
				return 0;
		} else if (key_eq(key, klen, "gaps")) {
			if (val.type != TOML_TABLE) {
				set_error(error, datum_line(val),
						"gaps must be a table (got %s); use [gaps] with inner, outer, or smart",
						type_name(val.type));
				return 0;
			}
			if (!validate_gaps_table(val, &candidate->gaps, error))
				return 0;
		} else if (klen == 0) {
			set_error(error, datum_line(val),
					"unknown empty key; use [gaps], [bindings], [[rules]] or [[devices]]");
			return 0;
		} else {
			char shown[48];
			config_format_text(key, klen, shown, sizeof(shown));
			set_error(error, datum_line(val),
					"unknown key '%s'; use [gaps], [bindings], [[rules]] or [[devices]]",
					shown);
			return 0;
		}
	}

	return 1;
}

int
config_parse(const char *buf, size_t len, const struct runtime_config *defaults,
		struct runtime_config *out, struct config_error *error)
{
	struct runtime_config candidate;
	toml_result_t res;
	const char *source = NULL;
	int ok;

	if (!buf || !defaults || !out) {
		set_error(error, 0, "invalid configuration parser arguments");
		return 0;
	}
	if (len > CONFIG_MAX_BYTES) {
		set_error(error, 0,
				"configuration exceeds %d byte limit", CONFIG_MAX_BYTES);
		return 0;
	}
	if (len > 0) {
		const char *nul = memchr(buf, '\0', len);
		if (nul) {
			const char *p;
			int line = 1;
			for (p = buf; p < nul; p++) {
				if (*p == '\n' && line < INT_MAX)
					line++;
			}
			set_error(error, line,
					"unexpected NUL byte; remove binary data from configuration");
			return 0;
		}
	}

	ensure_utf8_option();
	if (error && error->path[0] != '\0')
		source = error->path;

	res = toml_parse_named(buf, (int)len, source);
	if (!res.ok) {
		report_syntax_error(res.errmsg, error);
		toml_free(res);
		return 0;
	}

	candidate = *defaults;
	ok = validate_root(res.toptab, &candidate, error);
	toml_free(res);
	if (!ok)
		return 0;

	*out = candidate;
	clear_error(error);
	return 1;
}
