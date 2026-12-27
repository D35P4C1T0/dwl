/*
 * Advisory process ancestry check for opt-in terminal swallowing (A1f).
 * See LICENSE file for copyright and license details.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "ancestry.h"

#ifdef __linux__

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

enum {
	ANCESTRY_MAX_DEPTH = 64,
};

static int
parse_stat_ppid(const char *buf, size_t len, pid_t *out_ppid)
{
	size_t lparen = 0;
	size_t rparen = 0;
	int found_l = 0;
	int found_r = 0;
	size_t i;
	const char *p;
	char *end = NULL;
	long long val;

	/* Locate first '(' and last ')'; comm may contain spaces, parens, newlines. */
	for (i = 0; i < len; i++) {
		if (buf[i] == '(') {
			lparen = i;
			found_l = 1;
			break;
		}
	}
	for (i = len; i > 0; i--) {
		if (buf[i - 1] == ')') {
			rparen = i - 1;
			found_r = 1;
			break;
		}
	}
	if (!found_l || !found_r || rparen <= lparen)
		return 0;

	/* Expect ") <state> <ppid>" immediately after the closing parenthesis. */
	if (rparen + 4 >= len || buf[rparen + 1] != ' '
			|| buf[rparen + 2] == ' ' || buf[rparen + 2] == '\0'
			|| buf[rparen + 3] != ' ')
		return 0;

	p = buf + rparen + 4;
	if (*p < '0' || *p > '9')
		return 0;

	errno = 0;
	val = strtoll(p, &end, 10);
	if (errno != 0 || end == p)
		return 0;
	if (*end != ' ' && *end != '\n' && *end != '\0')
		return 0;
	if (val <= 0 || val > (long long)INT_MAX)
		return 0;

	*out_ppid = (pid_t)val;
	return 1;
}

static int
read_parent_pid(pid_t pid, pid_t *out_ppid)
{
	char path[64];
	char buf[2048];
	int fd;
	size_t total = 0;
	int n;

	n = snprintf(path, sizeof(path), "/proc/%lld/stat", (long long)pid);
	if (n <= 0 || (size_t)n >= sizeof(path))
		return 0;

	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;

	while (total < sizeof(buf) - 1) {
		ssize_t r = read(fd, buf + total, sizeof(buf) - 1 - total);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			close(fd);
			return 0;
		}
		if (r == 0)
			break;
		total += (size_t)r;
	}
	close(fd);
	buf[total] = '\0';

	return parse_stat_ppid(buf, total, out_ppid);
}

int
process_descends_from(pid_t child, pid_t ancestor)
{
	pid_t cur = child;
	int depth;

	if (child <= 0 || ancestor <= 0 || child == ancestor)
		return 0;

	for (depth = 0; depth < ANCESTRY_MAX_DEPTH; depth++) {
		pid_t ppid = 0;
		if (!read_parent_pid(cur, &ppid))
			return 0;
		if (ppid == ancestor)
			return 1;
		if (ppid == cur)
			return 0;
		cur = ppid;
	}
	return 0;
}

#else

int
process_descends_from(pid_t child, pid_t ancestor)
{
	(void)child;
	(void)ancestor;
	return 0;
}

#endif
