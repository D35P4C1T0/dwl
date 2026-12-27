/*
 * Small bounded, allocation-free JSON writer for dwl IPC replies (Task B2a).
 */
#include "json.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int
json_append(struct json *j, const char *data, size_t n)
{
	if (n >= j->cap - j->len)
		return 0;
	memcpy(j->buf + j->len, data, n);
	j->len += n;
	j->buf[j->len] = '\0';
	return 1;
}

static int
is_cont(unsigned char b)
{
	return (b & 0xc0u) == 0x80u;
}

/* Return byte length (2..4) if `p` starts a valid RFC 3629 UTF-8 scalar value,
 * or 0 if invalid. Relies on NUL termination so continuation checks never read
 * past the end of the string. */
static size_t
utf8_valid_len(const unsigned char *p)
{
	unsigned char b0 = p[0];

	if (b0 >= 0xc2u && b0 <= 0xdfu) {
		return is_cont(p[1]) ? 2 : 0;
	}
	if (b0 == 0xe0u) {
		return (p[1] >= 0xa0u && p[1] <= 0xbfu && is_cont(p[2])) ? 3 : 0;
	}
	if ((b0 >= 0xe1u && b0 <= 0xecu) || (b0 >= 0xeeu && b0 <= 0xefu)) {
		return (is_cont(p[1]) && is_cont(p[2])) ? 3 : 0;
	}
	if (b0 == 0xedu) {
		return (p[1] >= 0x80u && p[1] <= 0x9fu && is_cont(p[2])) ? 3 : 0;
	}
	if (b0 == 0xf0u) {
		return (p[1] >= 0x90u && p[1] <= 0xbfu
				&& is_cont(p[2]) && is_cont(p[3])) ? 4 : 0;
	}
	if (b0 >= 0xf1u && b0 <= 0xf3u) {
		return (is_cont(p[1]) && is_cont(p[2]) && is_cont(p[3])) ? 4 : 0;
	}
	if (b0 == 0xf4u) {
		return (p[1] >= 0x80u && p[1] <= 0x8fu
				&& is_cont(p[2]) && is_cont(p[3])) ? 4 : 0;
	}
	return 0;
}

void
json_init(struct json *j, char *buf, size_t cap)
{
	if (!j)
		return;
	j->buf = buf;
	j->cap = cap;
	j->len = 0;
	if (!buf || cap == 0) {
		j->cap = 0;
		j->failed = 1;
		return;
	}
	j->failed = 0;
	j->buf[0] = '\0';
}

void
json_printf(struct json *j, const char *fmt, ...)
{
	va_list ap;
	size_t avail;
	int n;

	if (!j || j->failed)
		return;
	if (!fmt) {
		j->failed = 1;
		return;
	}

	avail = j->cap - j->len;
	va_start(ap, fmt);
	n = vsnprintf(j->buf + j->len, avail, fmt, ap);
	va_end(ap);

	if (n < 0 || (size_t)n >= avail) {
		j->buf[j->len] = '\0';
		j->failed = 1;
		return;
	}
	j->len += (size_t)n;
}

void
json_string(struct json *j, const char *s)
{
	static const char hex[] = "0123456789abcdef";
	static const char fffd[3] = { '\xef', '\xbf', '\xbd' };
	const unsigned char *p;
	size_t start;

	if (!j || j->failed)
		return;

	start = j->len;
	if (!json_append(j, "\"", 1))
		goto fail;

	for (p = (const unsigned char *)(s ? s : ""); *p; ) {
		unsigned char c = *p;

		if (c < 0x80u) {
			const char *esc = NULL;
			char ubuf[6];

			switch (c) {
			case '"':  esc = "\\\""; break;
			case '\\': esc = "\\\\"; break;
			case '\b': esc = "\\b";  break;
			case '\f': esc = "\\f";  break;
			case '\n': esc = "\\n";  break;
			case '\r': esc = "\\r";  break;
			case '\t': esc = "\\t";  break;
			default: break;
			}
			if (esc) {
				if (!json_append(j, esc, 2))
					goto fail;
			} else if (c < 0x20u || c == 0x7fu) {
				ubuf[0] = '\\';
				ubuf[1] = 'u';
				ubuf[2] = '0';
				ubuf[3] = '0';
				ubuf[4] = hex[(c >> 4) & 0xfu];
				ubuf[5] = hex[c & 0xfu];
				if (!json_append(j, ubuf, 6))
					goto fail;
			} else {
				char ch = (char)c;
				if (!json_append(j, &ch, 1))
					goto fail;
			}
			p++;
		} else {
			size_t n = utf8_valid_len(p);
			if (n > 0) {
				if (!json_append(j, (const char *)p, n))
					goto fail;
				p += n;
			} else {
				if (!json_append(j, fffd, sizeof(fffd)))
					goto fail;
				p++;
			}
		}
	}

	if (!json_append(j, "\"", 1))
		goto fail;
	return;

fail:
	j->len = start;
	j->buf[j->len] = '\0';
	j->failed = 1;
}
