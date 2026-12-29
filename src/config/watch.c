/*
 * Stat-based change detector for opt-in runtime config watching (A2e).
 * See LICENSE file for copyright and license details.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "watch.h"

#include <errno.h>
#include <string.h>

static int
sample_regular(const char *path, struct stat *st)
{
	int r;

	if (!path || !path[0])
		return 0;
	do {
		r = stat(path, st);
	} while (r < 0 && errno == EINTR);
	return r == 0 && S_ISREG(st->st_mode);
}

static int
same_stat(const struct stat *a, const struct stat *b)
{
	return a->st_dev == b->st_dev
		&& a->st_ino == b->st_ino
		&& a->st_size == b->st_size
		&& a->st_mtim.tv_sec == b->st_mtim.tv_sec
		&& a->st_mtim.tv_nsec == b->st_mtim.tv_nsec
		&& a->st_ctim.tv_sec == b->st_ctim.tv_sec
		&& a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

static void
reset_watch(struct config_watch *watch)
{
	memset(&watch->last, 0, sizeof(watch->last));
	watch->present = 0;
	watch->pending = 0;
}

void
config_watch_init(struct config_watch *watch, const char *path)
{
	struct stat st;

	if (!watch)
		return;
	reset_watch(watch);
	if (sample_regular(path, &st)) {
		watch->last = st;
		watch->present = 1;
	}
}

int
config_watch_poll(struct config_watch *watch, const char *path)
{
	struct stat st;

	if (!watch)
		return 0;
	if (!sample_regular(path, &st)) {
		reset_watch(watch);
		return 0;
	}
	if (!watch->present || !same_stat(&watch->last, &st)) {
		watch->last = st;
		watch->present = 1;
		watch->pending = 1;
		return 0;
	}
	if (!watch->pending)
		return 0;
	watch->pending = 0;
	return 1;
}
