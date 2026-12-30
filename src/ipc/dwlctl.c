/*
 * Standalone control-socket CLI for dwl (C2a/C2b/C2c/C2d/C2e/C2h).
 * See LICENSE file for copyright and license details.
 *
 * Handles offline `config check [path]` via config_load, or joins argv with
 * IPC_VERSION, validates token characters, connects to IPC_SOCKET_FMT under
 * absolute XDG_RUNTIME_DIR and basename WAYLAND_DISPLAY, checks peer euid via
 * SO_PEERCRED, exchanges SOCK_SEQPACKET message(s), and prints and flushes
 * each JSON reply plus newline to stdout.
 */

#define _GNU_SOURCE

#include "protocol.h"
#include "../config/runtime.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#ifndef __linux__
int
main(void)
{
	fputs("dwlctl requires Linux peer credentials\n", stderr);
	return 1;
}
#else
#define IPC_TIMEOUT_MS 2000

static int64_t
now_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return -1;
	return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
}

static void
usage(FILE *fp)
{
	fprintf(fp,
		"Usage: dwlctl clients|outputs|tags|bindings|capabilities|subscribe|reload\n"
		"       dwlctl inspect <client-id>\n"
		"       dwlctl focus|swap|resize <client-id> <left|right|up|down>\n"
		"       dwlctl view|toggleview <output-id> <mask>\n"
		"       dwlctl layout <output-id> <tile|monocle|floating|centered|previous>\n"
		"       dwlctl gaps <output-id> <on|off|toggle>\n"
		"       dwlctl floating|fullscreen <client-id> <on|off|toggle>\n"
		"       dwlctl batch <op id value>... (1-%d: layout|gaps|floating|fullscreen|resize)\n"
		"       dwlctl previous <output-id>\n"
		"       dwlctl config check [path]\n"
		"       dwlctl config show\n"
		"       dwlctl --help\n",
		IPC_BATCH_MAX);
}

static int
cmd_config_check(int argc, char *argv[])
{
	const struct runtime_config defaults = {0};
	struct runtime_config parsed;
	struct config_error err;
	const char *path;

	if (argc < 3 || strcmp(argv[2], "check") != 0 || argc > 4) {
		usage(stderr);
		return 2;
	}
	path = argc == 4 ? argv[3] : NULL;
	if (config_load(path, &defaults, &parsed, &err) == CONFIG_OK) {
		if (printf("%s: ok\n", err.path) < 0 || fflush(stdout) != 0) {
			fprintf(stderr, "dwlctl: failed writing stdout\n");
			return 1;
		}
		return 0;
	}
	fprintf(stderr, "%s", err.path[0] ? err.path : "dwlctl");
	if (err.line > 0)
		fprintf(stderr, ":%d", err.line);
	fprintf(stderr, ": %s\n", err.message);
	return 1;
}

static int
valid_token(const char *s)
{
	size_t i;

	if (!s || s[0] == '\0')
		return 0;
	for (i = 0; s[i] != '\0'; i++) {
		unsigned char c = (unsigned char)s[i];
		if (c <= 0x20 || c >= 0x7f)
			return 0;
	}
	return 1;
}

static int
valid_display_name(const char *s)
{
	if (!valid_token(s))
		return 0;
	if (strchr(s, '/') != NULL)
		return 0;
	if (strcmp(s, ".") == 0 || strcmp(s, "..") == 0)
		return 0;
	return 1;
}

static int
build_request(int argc, char *argv[], char *buf, size_t cap, size_t *len_out)
{
	size_t ver_len = strlen(IPC_VERSION);
	size_t pos = 0;
	int i;

	if (ver_len > cap)
		return -1;
	memcpy(buf, IPC_VERSION, ver_len);
	pos = ver_len;

	for (i = 1; i < argc; i++) {
		size_t tok_len;
		if (!valid_token(argv[i])) {
			fprintf(stderr, "dwlctl: invalid argument token\n");
			return -1;
		}
		tok_len = strlen(argv[i]);
		if (tok_len + 1 > cap - pos) {
			fprintf(stderr, "dwlctl: request exceeds %zu bytes\n", cap);
			return -1;
		}
		buf[pos++] = ' ';
		memcpy(buf + pos, argv[i], tok_len);
		pos += tok_len;
	}

	*len_out = pos;
	return 0;
}

static int
wait_fd(int fd, short events, int64_t deadline)
{
	struct pollfd pfd;
	int64_t rem;
	int timeout;
	int rc;

	for (;;) {
		if (deadline < 0) {
			timeout = -1;
		} else {
			rem = deadline - now_ms();
			if (rem <= 0) {
				errno = ETIMEDOUT;
				return -1;
			}
			timeout = (int)rem;
		}
		pfd.fd = fd;
		pfd.events = events;
		pfd.revents = 0;
		rc = poll(&pfd, 1, timeout);
		if (rc < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		if (rc == 0) {
			errno = ETIMEDOUT;
			return -1;
		}
		return 0;
	}
}

static int
connect_ipc_socket(void)
{
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	const char *display = getenv("WAYLAND_DISPLAY");
	struct sockaddr_un addr;
	struct timeval tv;
	struct ucred cred;
	socklen_t cred_len = sizeof(cred);
	int fd, n;

	if (!runtime_dir || runtime_dir[0] != '/') {
		fprintf(stderr, "dwlctl: XDG_RUNTIME_DIR must be an absolute path\n");
		return -1;
	}
	if (!display || !valid_display_name(display)) {
		fprintf(stderr, "dwlctl: WAYLAND_DISPLAY must be a simple basename\n");
		return -1;
	}

	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	n = snprintf(addr.sun_path, sizeof(addr.sun_path),
			IPC_SOCKET_FMT, runtime_dir, display);
	if (n < 0 || (size_t)n >= sizeof(addr.sun_path)) {
		fprintf(stderr, "dwlctl: socket path too long\n");
		return -1;
	}

	fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
	if (fd < 0) {
		fprintf(stderr, "dwlctl: socket: %s\n", strerror(errno));
		return -1;
	}

	tv.tv_sec = IPC_TIMEOUT_MS / 1000;
	tv.tv_usec = (IPC_TIMEOUT_MS % 1000) * 1000;
	(void)setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

	if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
		fprintf(stderr, "dwlctl: connect %s: %s\n",
				addr.sun_path, strerror(errno));
		close(fd);
		return -1;
	}

	if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &cred_len) < 0 ||
			cred_len != sizeof(cred)) {
		fprintf(stderr, "dwlctl: SO_PEERCRED: %s\n", strerror(errno));
		close(fd);
		return -1;
	}
	if (cred.uid != geteuid()) {
		fprintf(stderr, "dwlctl: peer uid %u does not match euid %u\n",
				(unsigned)cred.uid, (unsigned)geteuid());
		close(fd);
		return -1;
	}

	return fd;
}

static int
send_request(int fd, const char *req, size_t req_len, int64_t deadline)
{
	ssize_t n;

	for (;;) {
		if (wait_fd(fd, POLLOUT, deadline) < 0) {
			fprintf(stderr, "dwlctl: send timed out\n");
			return -1;
		}
		n = send(fd, req, req_len, MSG_NOSIGNAL);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "dwlctl: send: %s\n", strerror(errno));
			return -1;
		}
		if ((size_t)n != req_len) {
			fprintf(stderr, "dwlctl: short send (%zd/%zu)\n", n, req_len);
			return -1;
		}
		return 0;
	}
}

static ssize_t
recv_reply(int fd, char *buf, size_t cap, int64_t deadline)
{
	struct iovec iov;
	struct msghdr msg;
	ssize_t n;

	for (;;) {
		if (wait_fd(fd, POLLIN, deadline) < 0) {
			fprintf(stderr, "dwlctl: reply timed out\n");
			return -1;
		}
		memset(&msg, 0, sizeof(msg));
		iov.iov_base = buf;
		iov.iov_len = cap;
		msg.msg_iov = &iov;
		msg.msg_iovlen = 1;

		n = recvmsg(fd, &msg, 0);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			fprintf(stderr, "dwlctl: recv: %s\n", strerror(errno));
			return -1;
		}
		if (n == 0) {
			fprintf(stderr, "dwlctl: empty reply (peer closed socket)\n");
			return -1;
		}
		if (msg.msg_flags & MSG_TRUNC) {
			fprintf(stderr, "dwlctl: reply truncated (exceeds %zu bytes)\n", cap);
			return -1;
		}
		return n;
	}
}

/*
 * Validate packet framing and prefix, print JSON + newline, and flush stdout.
 * Returns 1 for {"ok":true,..., 0 for {"ok":false,..., -1 on error.
 */
static int
handle_reply(const char *reply, ssize_t n)
{
	static const char ok_true[] = "{\"ok\":true,";
	static const char ok_false[] = "{\"ok\":false,";
	int is_ok;

	if (memchr(reply, '\0', (size_t)n) != NULL) {
		fprintf(stderr, "dwlctl: reply contains embedded NUL\n");
		return -1;
	}

	if ((size_t)n >= sizeof(ok_true) - 1 &&
			memcmp(reply, ok_true, sizeof(ok_true) - 1) == 0) {
		is_ok = 1;
	} else if ((size_t)n >= sizeof(ok_false) - 1 &&
			memcmp(reply, ok_false, sizeof(ok_false) - 1) == 0) {
		is_ok = 0;
	} else {
		fprintf(stderr, "dwlctl: malformed reply prefix\n");
		return -1;
	}

	if (fwrite(reply, 1, (size_t)n, stdout) != (size_t)n ||
			fputc('\n', stdout) == EOF || fflush(stdout) != 0) {
		fprintf(stderr, "dwlctl: failed writing stdout\n");
		return -1;
	}

	return is_ok;
}

int
main(int argc, char *argv[])
{
	char req[IPC_REQUEST_MAX];
	static char reply[IPC_REPLY_MAX];
	size_t req_len = 0;
	int64_t deadline;
	ssize_t n;
	int fd, is_subscribe, status;

	if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
		usage(stdout);
		return 0;
	}
	if (argc < 2) {
		usage(stderr);
		return 2;
	}
	if (strcmp(argv[1], "config") == 0
			&& !(argc == 3 && strcmp(argv[2], "show") == 0))
		return cmd_config_check(argc, argv);

	if (build_request(argc, argv, req, sizeof(req), &req_len) < 0)
		return 1;

	is_subscribe = (argc == 2 && strcmp(argv[1], "subscribe") == 0);

	fd = connect_ipc_socket();
	if (fd < 0)
		return 1;

	deadline = now_ms() + IPC_TIMEOUT_MS;
	if (send_request(fd, req, req_len, deadline) < 0) {
		close(fd);
		return 1;
	}

	n = recv_reply(fd, reply, sizeof(reply), deadline);
	if (n < 0) {
		close(fd);
		return 1;
	}

	status = handle_reply(reply, n);
	if (!is_subscribe || status != 1) {
		close(fd);
		return status == 1 ? 0 : 1;
	}

	/* Clear receive timeout and stream events indefinitely until error or EOF. */
	{
		struct timeval tv = { 0, 0 };
		(void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	}
	for (;;) {
		n = recv_reply(fd, reply, sizeof(reply), -1);
		if (n < 0) {
			close(fd);
			return 1;
		}
		if (handle_reply(reply, n) != 1) {
			close(fd);
			return 1;
		}
	}
}
#endif
