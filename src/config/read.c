/*
 * Safe bounded reader for runtime configuration files (A2d).
 * See LICENSE file for copyright and license details.
 */
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "runtime.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void
clear_error(struct config_error *error)
{
	if (!error)
		return;
	error->path[0] = '\0';
	error->line = 0;
	error->message[0] = '\0';
}

static void
set_error_msg(struct config_error *error, const char *msg)
{
	if (!error)
		return;
	snprintf(error->message, sizeof(error->message), "%s", msg);
}

static void
set_errno_msg(struct config_error *error, const char *action, int errnum)
{
	const char *detail;

	if (!error)
		return;
	detail = strerror(errnum);
	if (!detail)
		detail = "unknown error";
	snprintf(error->message, sizeof(error->message), "%s: %s", action, detail);
}

static void
set_oversize_msg(struct config_error *error)
{
	if (!error)
		return;
	snprintf(error->message, sizeof(error->message),
			"configuration exceeds maximum size of %u bytes",
			(unsigned)CONFIG_MAX_BYTES);
}

int
config_resolve_path(const char *path, char out[CONFIG_PATH_MAX], const char **err_msg)
{
	static const char xdg_suffix[] = "/dwl/config.toml";
	static const char home_suffix[] = "/.config/dwl/config.toml";
	const char *base;
	const char *suffix;
	size_t base_len;
	size_t suffix_len;

	if (path != NULL) {
		size_t path_len;

		if (path[0] == '\0') {
			*err_msg = "empty configuration path";
			return 0;
		}
		path_len = strlen(path);
		if (path_len >= CONFIG_PATH_MAX) {
			*err_msg = "configuration path exceeds maximum length";
			return 0;
		}
		memcpy(out, path, path_len + 1);
		return 1;
	}

	base = getenv("XDG_CONFIG_HOME");
	if (base != NULL && base[0] == '/') {
		suffix = xdg_suffix;
		suffix_len = sizeof(xdg_suffix) - 1;
	} else {
		base = getenv("HOME");
		if (base == NULL || base[0] != '/') {
			*err_msg = "neither XDG_CONFIG_HOME nor HOME is an absolute path";
			return 0;
		}
		suffix = home_suffix;
		suffix_len = sizeof(home_suffix) - 1;
	}

	base_len = strlen(base);
	while (base_len > 0 && base[base_len - 1] == '/')
		base_len--;

	if (base_len >= CONFIG_PATH_MAX || suffix_len >= CONFIG_PATH_MAX - base_len) {
		*err_msg = "configuration path exceeds maximum length";
		return 0;
	}

	if (base_len > 0)
		memcpy(out, base, base_len);
	memcpy(out + base_len, suffix, suffix_len + 1);
	return 1;
}

enum config_result
config_read(const char *path, char *buf, size_t *len, struct config_error *error)
{
	char resolved[CONFIG_PATH_MAX];
	const char *resolve_err = NULL;
	struct stat st;
	size_t total;
	int fd;

	if (!buf || !len) {
		clear_error(error);
		set_error_msg(error, "invalid read arguments");
		return CONFIG_ERROR;
	}

	/* Resolve before clearing error so callers aliasing error->path remain safe. */
	if (!config_resolve_path(path, resolved, &resolve_err)) {
		clear_error(error);
		set_error_msg(error, resolve_err);
		return CONFIG_ERROR;
	}

	clear_error(error);
	if (error)
		memcpy(error->path, resolved, strlen(resolved) + 1);

	do {
		fd = open(resolved, O_RDONLY | O_CLOEXEC | O_NOCTTY | O_NONBLOCK);
	} while (fd < 0 && errno == EINTR);
	if (fd < 0) {
		int saved = errno;
		set_errno_msg(error, "cannot open configuration", saved);
		return saved == ENOENT ? CONFIG_MISSING : CONFIG_ERROR;
	}

	if (fstat(fd, &st) < 0) {
		int saved = errno;
		close(fd);
		set_errno_msg(error, "cannot stat configuration", saved);
		return CONFIG_ERROR;
	}

	if (!S_ISREG(st.st_mode)) {
		close(fd);
		set_error_msg(error, S_ISDIR(st.st_mode)
				? "configuration path is a directory"
				: "configuration path is not a regular file");
		return CONFIG_ERROR;
	}

	if (st.st_size > (off_t)CONFIG_MAX_BYTES) {
		close(fd);
		set_oversize_msg(error);
		return CONFIG_ERROR;
	}

	total = 0;
	for (;;) {
		ssize_t n = read(fd, buf + total, (size_t)CONFIG_MAX_BYTES + 1 - total);
		if (n < 0) {
			int saved = errno;
			if (saved == EINTR)
				continue;
			close(fd);
			buf[0] = '\0';
			set_errno_msg(error, "cannot read configuration", saved);
			return CONFIG_ERROR;
		}
		if (n == 0)
			break;
		total += (size_t)n;
		if (total > CONFIG_MAX_BYTES) {
			close(fd);
			buf[0] = '\0';
			set_oversize_msg(error);
			return CONFIG_ERROR;
		}
	}
	close(fd);

	if (total > 0 && memchr(buf, '\0', total) != NULL) {
		buf[0] = '\0';
		set_error_msg(error, "configuration contains NUL byte");
		return CONFIG_ERROR;
	}

	buf[total] = '\0';
	*len = total;
	return CONFIG_OK;
}
