/*
 * Standalone strict C tests for src/ancestry.{h,c} (A1f).
 * See LICENSE file for copyright and license details.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "ancestry.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __linux__
#include <sys/prctl.h>
#endif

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

static int
write_all(int fd, const void *buf, size_t len)
{
	const char *p = buf;

	while (len > 0) {
		ssize_t n = write(fd, p, len);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return 0;
		}
		p += n;
		len -= (size_t)n;
	}
	return 1;
}

static int
read_all(int fd, void *buf, size_t len)
{
	char *p = buf;

	while (len > 0) {
		ssize_t n = read(fd, p, len);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return 0;
		}
		if (n == 0)
			return 0;
		p += n;
		len -= (size_t)n;
	}
	return 1;
}

static void
wait_eof(int fd)
{
	char b;

	while (read(fd, &b, 1) < 0 && errno == EINTR)
		;
	close(fd);
}

static void
reap(pid_t pid)
{
	if (pid <= 0)
		return;
	while (waitpid(pid, NULL, 0) < 0 && errno == EINTR)
		;
}

static int
set_comm(const char *name)
{
#ifdef __linux__
	return prctl(PR_SET_NAME, name, 0, 0, 0) == 0;
#else
	(void)name;
	return 1;
#endif
}

static void
test_invalid_and_equal(void)
{
	pid_t self = getpid();

	CHECK(process_descends_from(self, self) == 0, "equal PID returns false");
	CHECK(process_descends_from(0, self) == 0, "child 0 returns false");
	CHECK(process_descends_from(self, 0) == 0, "ancestor 0 returns false");
	CHECK(process_descends_from(-1, self) == 0, "negative child returns false");
	CHECK(process_descends_from(self, -1) == 0, "negative ancestor returns false");
	CHECK(process_descends_from(0, 0) == 0, "both 0 returns false");
	CHECK(process_descends_from(-5, -5) == 0, "both negative returns false");
	CHECK(process_descends_from((pid_t)INT_MAX, self) == 0, "nonexistent child");
	CHECK(process_descends_from(self, (pid_t)INT_MAX) == 0, "nonexistent ancestor");
}

static void
test_siblings_and_reaped(void)
{
	int ctrl[2];
	int ready[2];
	pid_t self = getpid();
	pid_t c1, c2;
	char ack[2];
#ifdef __linux__
	const int expect = 1;
#else
	const int expect = 0;
#endif

	if (pipe(ctrl) != 0 || pipe(ready) != 0) {
		CHECK(0, "pipe failed");
		return;
	}

	c1 = fork();
	if (c1 == 0) {
		char b = 1;
		close(ctrl[1]);
		close(ready[0]);
		(void)write_all(ready[1], &b, 1);
		close(ready[1]);
		wait_eof(ctrl[0]);
		_exit(0);
	}

	c2 = fork();
	if (c2 == 0) {
		char b = 1;
		close(ctrl[1]);
		close(ready[0]);
		(void)write_all(ready[1], &b, 1);
		close(ready[1]);
		wait_eof(ctrl[0]);
		_exit(0);
	}

	close(ctrl[0]);
	close(ready[1]);
	CHECK(c1 > 0 && c2 > 0 && read_all(ready[0], ack, 2), "spawned siblings");
	close(ready[0]);

	if (c1 > 0 && c2 > 0) {
		CHECK(process_descends_from(c1, self) == expect, "direct child c1");
		CHECK(process_descends_from(c2, self) == expect, "direct child c2");
		CHECK(process_descends_from(self, c1) == 0, "reversed direction false");
		CHECK(process_descends_from(c1, c2) == 0, "sibling c1->c2 false");
		CHECK(process_descends_from(c2, c1) == 0, "sibling c2->c1 false");
	}

	close(ctrl[1]);
	reap(c1);
	reap(c2);

	if (c1 > 0)
		CHECK(process_descends_from(c1, self) == 0, "reaped child returns false");
}

static void
test_hostile_stat_names(void)
{
	int ctrl[2];
	int pids[2];
	pid_t self = getpid();
	pid_t child;
	pid_t gc = 0;
#ifdef __linux__
	const int expect = 1;
#else
	const int expect = 0;
#endif

	if (pipe(ctrl) != 0 || pipe(pids) != 0) {
		CHECK(0, "pipe failed");
		return;
	}

	child = fork();
	if (child == 0) {
		pid_t sub;
		close(ctrl[1]);
		close(pids[0]);
		/* Name includes spaces, '(' , ')' and '\n' (10 bytes < TASK_COMM_LEN). */
		if (!set_comm("a (b)\n) c "))
			_exit(1);
		sub = fork();
		if (sub == 0) {
			pid_t me = getpid();
			if (!set_comm("x) (\ny )"))
				_exit(1);
			(void)write_all(pids[1], &me, sizeof(me));
			close(pids[1]);
			wait_eof(ctrl[0]);
			_exit(0);
		}
		close(pids[1]);
		wait_eof(ctrl[0]);
		reap(sub);
		_exit(0);
	}

	close(ctrl[0]);
	close(pids[1]);
	CHECK(child > 0 && read_all(pids[0], &gc, sizeof(gc)) && gc > 0,
			"spawned hostile-name child and grandchild");
	close(pids[0]);

	if (child > 0 && gc > 0) {
		CHECK(process_descends_from(child, self) == expect,
				"hostile comm direct child");
		CHECK(process_descends_from(gc, child) == expect,
				"hostile comm grandchild->child");
		CHECK(process_descends_from(gc, self) == expect,
				"hostile comm grandchild->self");
		CHECK(process_descends_from(self, gc) == 0,
				"hostile comm reversed false");
	}

	close(ctrl[1]);
	reap(child);
}

static void
test_depth_bound_64(void)
{
	enum { CHAIN_LEN = 65 };
	int ctrl[2];
	int pids[2];
	pid_t self = getpid();
	pid_t chain[CHAIN_LEN];
	pid_t first;
	int i;
#ifdef __linux__
	const int expect = 1;
#else
	const int expect = 0;
#endif

	if (pipe(ctrl) != 0 || pipe(pids) != 0) {
		CHECK(0, "pipe failed");
		return;
	}

	first = fork();
	if (first == 0) {
		int depth;
		close(ctrl[1]);
		close(pids[0]);
		for (depth = 1; depth <= CHAIN_LEN; depth++) {
			pid_t me = getpid();
			if (!write_all(pids[1], &me, sizeof(me)))
				_exit(1);
			if (depth < CHAIN_LEN) {
				pid_t next = fork();
				if (next < 0)
					_exit(1);
				if (next > 0) {
					close(pids[1]);
					wait_eof(ctrl[0]);
					reap(next);
					_exit(0);
				}
			}
		}
		close(pids[1]);
		wait_eof(ctrl[0]);
		_exit(0);
	}

	close(ctrl[0]);
	close(pids[1]);
	for (i = 0; i < CHAIN_LEN; i++)
		chain[i] = 0;
	CHECK(first > 0 && read_all(pids[0], chain, sizeof(chain)),
			"spawned 65-deep fork chain");
	close(pids[0]);

	if (first > 0 && chain[CHAIN_LEN - 1] > 0) {
		CHECK(process_descends_from(chain[63], self) == expect,
				"depth 64 reaches ancestor");
		CHECK(process_descends_from(chain[64], self) == 0,
				"depth 65 stops at 64-hop bound");
		CHECK(process_descends_from(chain[64], chain[0]) == expect,
				"depth 64 from hop 65 to hop 1 reaches ancestor");
	}

	close(ctrl[1]);
	reap(first);
}

int
main(void)
{
	test_invalid_and_equal();
	test_siblings_and_reaped();
	test_hostile_stat_names();
	test_depth_bound_64();

	printf("ancestry tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
