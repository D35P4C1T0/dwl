/*
 * Small bounded, allocation-free JSON writer for dwl IPC replies (Task B2a).
 *
 * Capacity includes the terminating NUL byte. Any write that would truncate
 * sets `failed = 1` stickily while keeping `buf[len] == '\0'`.
 */
#ifndef DWL_IPC_JSON_H
#define DWL_IPC_JSON_H

#include <stddef.h>

struct json {
	char *buf;
	size_t cap;
	size_t len;
	int failed;
};

/* Initialize writer over caller-owned `buf` of `cap` bytes (including NUL).
 * Marks `failed = 1` immediately if `buf == NULL` or `cap == 0`. */
void json_init(struct json *j, char *buf, size_t cap);

/* Append formatted JSON fragment. Sets `failed = 1` stickily on truncation or
 * format error without leaving a partial write. */
void json_printf(struct json *j, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
	__attribute__((format(printf, 2, 3)))
#endif
	;

/* Append a double-quoted JSON string, escaping quotes, backslashes, and
 * control characters, preserving valid UTF-8, and replacing invalid UTF-8
 * bytes with U+FFFD. A NULL `s` is emitted as "". */
void json_string(struct json *j, const char *s);

#endif /* DWL_IPC_JSON_H */
