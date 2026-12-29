/* Bounded configuration reader checks. See LICENSE. */
#define _POSIX_C_SOURCE 200809L
#include "runtime.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
	fprintf(stderr, "test_read:%d: %s failed\n", __LINE__, #expr); \
	exit(EXIT_FAILURE); \
} } while (0)

static char buf[CONFIG_MAX_BYTES + 2];
static struct config_error error;

static void
write_file(const char *path, const char *data, size_t len)
{
	FILE *file = fopen(path, "wb");

	CHECK(file && fwrite(data, 1, len, file) == len);
	CHECK(fclose(file) == 0);
}

static void
expect(const char *path, enum config_result result, size_t size)
{
	size_t len = CONFIG_MAX_BYTES + 2;

	buf[CONFIG_MAX_BYTES + 1] = '!';
	CHECK(config_read(path, buf, &len, &error) == result);
	CHECK(buf[CONFIG_MAX_BYTES + 1] == '!');
	CHECK(error.line == 0);
	if (result == CONFIG_OK) {
		CHECK(len == size && buf[len] == '\0');
		CHECK(!error.message[0]);
	} else {
		CHECK(len == CONFIG_MAX_BYTES + 2 && error.message[0]);
	}
}

int
main(void)
{
	char dir[] = "/tmp/dwl-read-XXXXXX";
	char long_path[CONFIG_PATH_MAX + 1];
	static char data[CONFIG_MAX_BYTES + 1];
	int before, after, i;

	CHECK(mkdtemp(dir) && chdir(dir) == 0);
	CHECK(mkdir(".config", 0700) == 0 && mkdir(".config/dwl", 0700) == 0);
	CHECK(mkdir("dwl", 0700) == 0);
	write_file(".config/dwl/config.toml", "home", 4);
	CHECK(setenv("HOME", dir, 1) == 0 && setenv("XDG_CONFIG_HOME", dir, 1) == 0);
	expect(NULL, CONFIG_MISSING, 0);
	CHECK(strstr(error.path, "/dwl/config.toml"));
	write_file("dwl/config.toml", "xdg", 3);
	expect(NULL, CONFIG_OK, 3);
	CHECK(strcmp(buf, "xdg") == 0);
	CHECK(setenv("XDG_CONFIG_HOME", "relative", 1) == 0);
	expect(NULL, CONFIG_OK, 4);
	CHECK(strcmp(buf, "home") == 0);
	CHECK(unsetenv("XDG_CONFIG_HOME") == 0);
	expect(NULL, CONFIG_OK, 4);
	CHECK(unsetenv("HOME") == 0);
	expect(NULL, CONFIG_ERROR, 0);
	memset(long_path, 'a', sizeof(long_path) - 1);
	long_path[sizeof(long_path) - 1] = '\0';
	expect(long_path, CONFIG_ERROR, 0);
	expect("", CONFIG_ERROR, 0);

	memset(data, 'x', sizeof(data));
	write_file("file", data, CONFIG_MAX_BYTES);
	expect("file", CONFIG_OK, CONFIG_MAX_BYTES);
	CHECK(memcmp(data, buf, CONFIG_MAX_BYTES) == 0);
	write_file("file", data, sizeof(data));
	expect("file", CONFIG_ERROR, 0);
	write_file("file", "", 0);
	expect("file", CONFIG_OK, 0);
	write_file("file", "a\0b", 3);
	CHECK(mkfifo("pipe", 0600) == 0);
	CHECK(symlink("dwl/config.toml", "link") == 0);
	before = open(".", O_RDONLY);
	CHECK(before >= 0 && close(before) == 0);
	alarm(5);
	for (i = 0; i < 16; i++) {
		expect("pipe", CONFIG_ERROR, 0);
		expect("dwl", CONFIG_ERROR, 0);
		expect("file", CONFIG_ERROR, 0);
		CHECK(strstr(error.message, "NUL"));
		expect("file/child", CONFIG_ERROR, 0);
		expect("link", CONFIG_OK, 3);
	}
	alarm(0);
	after = open(".", O_RDONLY);
	CHECK(after == before && close(after) == 0);

	CHECK(unlink("file") == 0 && unlink("pipe") == 0 && unlink("link") == 0);
	CHECK(unlink("dwl/config.toml") == 0 && rmdir("dwl") == 0);
	CHECK(unlink(".config/dwl/config.toml") == 0 && rmdir(".config/dwl") == 0);
	CHECK(rmdir(".config") == 0 && chdir("/") == 0 && rmdir(dir) == 0);
	puts("PASS bounded configuration reads, path lookup and descriptor cleanup");
	return 0;
}
