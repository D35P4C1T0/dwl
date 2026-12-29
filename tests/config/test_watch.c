/* Deterministic tests for src/config/watch.c (A2e). See LICENSE. */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "watch.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "test_watch:%d: %s failed\n", __LINE__, #expr); \
	exit(EXIT_FAILURE); \
} } while (0)

static void
write_at(const char *path, const char *data, time_t sec, long nsec)
{
	struct timespec ts[2] = { { sec, nsec }, { sec, nsec } };
	FILE *fp = fopen(path, "wb");
	size_t len = strlen(data);

	CHECK(fp && fwrite(data, 1, len, fp) == len && fclose(fp) == 0);
	CHECK(utimensat(AT_FDCWD, path, ts, 0) == 0);
}

static void
expect_trigger(struct config_watch *w, const char *path)
{
	CHECK(config_watch_poll(w, path) == 0
			&& config_watch_poll(w, path) == 1
			&& config_watch_poll(w, path) == 0);
}

int
main(void)
{
	char dir[] = "/tmp/dwl-watch-XXXXXX";
	struct config_watch w1, w2, w3;
	struct stat before, after;

	CHECK(mkdtemp(dir) && chdir(dir) == 0);

	/* Missing parent, then directory and file creation. */
	config_watch_init(&w1, "sub/cfg");
	CHECK(!w1.present && !w1.pending && config_watch_poll(&w1, "sub/cfg") == 0);
	CHECK(mkdir("sub", 0700) == 0 && config_watch_poll(&w1, "sub/cfg") == 0);
	write_at("sub/cfg", "a=1\n", 1700000000, 100);
	expect_trigger(&w1, "sub/cfg");

	/* Initial baseline on an existing file does not fire. */
	config_watch_init(&w1, "sub/cfg");
	CHECK(w1.present && !w1.pending);
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0 && config_watch_poll(&w1, "sub/cfg") == 0);

	/* Same-size atomic replacement with preserved mtime (sec + nsec). */
	CHECK(stat("sub/cfg", &before) == 0);
	write_at("sub/tmp", "a=2\n", before.st_mtim.tv_sec, before.st_mtim.tv_nsec);
	CHECK(rename("sub/tmp", "sub/cfg") == 0 && stat("sub/cfg", &after) == 0);
	CHECK(after.st_size == before.st_size && after.st_ino != before.st_ino);
	CHECK(after.st_mtim.tv_sec == before.st_mtim.tv_sec
			&& after.st_mtim.tv_nsec == before.st_mtim.tv_nsec);
	expect_trigger(&w1, "sub/cfg");

	/* Individual fields (dev, ino, size, mtim, ctim); atim alone ignored. */
	w1.last.st_atim.tv_sec += 1;
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0);
	w1.last.st_dev += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_ino += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_size += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_mtim.tv_sec += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_mtim.tv_nsec += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_ctim.tv_sec += 1; expect_trigger(&w1, "sub/cfg");
	w1.last.st_ctim.tv_nsec += 1; expect_trigger(&w1, "sub/cfg");

	/* Burst of changes triggers once after settling. */
	write_at("sub/cfg", "a=22\n", 1700000001, 200);
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0);
	write_at("sub/cfg", "a=333\n", 1700000002, 300);
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0);
	write_at("sub/cfg", "a=4444\n", 1700000003, 400);
	expect_trigger(&w1, "sub/cfg");

	/* Inaccessible directory resets stability and retries on recovery. */
	if (geteuid() != 0) {
		CHECK(chmod("sub", 0000) == 0 && config_watch_poll(&w1, "sub/cfg") == 0 && !w1.present);
		CHECK(chmod("sub", 0700) == 0);
		expect_trigger(&w1, "sub/cfg");
	}

	/* Deletion resets pending stability; recreation needs two stable polls. */
	write_at("sub/cfg", "a=5\n", 1700000004, 500);
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0 && w1.pending && unlink("sub/cfg") == 0);
	CHECK(config_watch_poll(&w1, "sub/cfg") == 0 && !w1.present && !w1.pending);
	write_at("sub/cfg", "a=5\n", 1700000004, 500);
	expect_trigger(&w1, "sub/cfg");

	/* Symlink tracks target edits, retargeting, dangling and recovery. */
	write_at("t1", "x=1\n", 1700000005, 10);
	write_at("t2", "x=2\n", 1700000005, 10);
	CHECK(symlink("t1", "link") == 0);
	config_watch_init(&w2, "link");
	CHECK(config_watch_poll(&w2, "link") == 0);
	write_at("t1", "x=11\n", 1700000006, 20);
	expect_trigger(&w2, "link");
	CHECK(symlink("t2", "link.tmp") == 0 && rename("link.tmp", "link") == 0);
	expect_trigger(&w2, "link");
	CHECK(unlink("t2") == 0 && config_watch_poll(&w2, "link") == 0 && !w2.present);
	write_at("t2", "x=3\n", 1700000007, 30);
	expect_trigger(&w2, "link");

	/* Nonregular FIFO and directory reset stability; regular replacement works. */
	CHECK(mkfifo("fifo", 0600) == 0);
	config_watch_init(&w3, "fifo");
	CHECK(!w3.present && config_watch_poll(&w3, "fifo") == 0 && config_watch_poll(&w3, "sub") == 0);
	CHECK(unlink("fifo") == 0);
	write_at("fifo", "ok\n", 1700000008, 10);
	expect_trigger(&w3, "fifo");
	CHECK(unlink("fifo") == 0 && mkfifo("fifo", 0600) == 0);
	CHECK(config_watch_poll(&w3, "fifo") == 0 && !w3.present);

	/* Independent watches do not interfere; NULL/empty paths are safe. */
	write_at("sub/cfg", "a=9\n", 1700000009, 900);
	CHECK(config_watch_poll(&w2, "link") == 0 && config_watch_poll(&w1, "sub/cfg") == 0);
	CHECK(config_watch_poll(&w2, "link") == 0 && config_watch_poll(&w1, "sub/cfg") == 1);
	CHECK(config_watch_poll(&w2, "link") == 0);
	config_watch_init(NULL, "sub/cfg");
	CHECK(config_watch_poll(NULL, "sub/cfg") == 0 && config_watch_poll(&w1, NULL) == 0 && !w1.present);
	CHECK(config_watch_poll(&w1, "") == 0 && !w1.present);

	CHECK(unlink("sub/cfg") == 0 && rmdir("sub") == 0 && unlink("t1") == 0 && unlink("t2") == 0);
	CHECK(unlink("link") == 0 && unlink("fifo") == 0 && chdir("/") == 0 && rmdir(dir) == 0);
	puts("PASS config watch baseline, replacement, burst, symlink, FIFO and isolation");
	return 0;
}
