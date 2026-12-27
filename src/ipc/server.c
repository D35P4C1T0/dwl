/* One request per connection on the Wayland event loop. */
#define _GNU_SOURCE
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include "server.h"
#include "json.h"

#ifdef __linux__
enum { MAX_PEERS = 16, MAX_STREAMS = 8, DEADLINE_MS = 1500 };

struct peer {
	int fd, subscribed;
	struct wl_event_source *read, *timer;
};

static struct peer peers[MAX_PEERS];
static struct wl_event_source *listener;
static struct wl_event_loop *event_loop;
static IpcHandler handler;
static struct sockaddr_un address = { .sun_family = AF_UNIX };
static struct stat bound;
static int server = -1;
static int streams;

static int
drop(void *data)
{
	struct peer *p = data;

	if (p->read)
		wl_event_source_remove(p->read);
	if (p->timer)
		wl_event_source_remove(p->timer);
	if (p->subscribed)
		streams--;
	close(p->fd);
	*p = (struct peer){0};
	return 0;
}

int
ipc_subscribed(void)
{
	return streams != 0;
}

void
ipc_disconnect(void)
{
	struct peer *p;

	for (p = peers; p < peers + MAX_PEERS; p++)
		if (p->subscribed)
			drop(p);
}

void
ipc_publish(void)
{
	static const char state[] = "{\"ok\":true,\"event\":\"state\"}";
	struct peer *p;

	/* No userspace queue. A full socket costs the subscriber its stream. */
	for (p = peers; p < peers + MAX_PEERS; p++)
		if (p->subscribed && send(p->fd, state, sizeof(state) - 1, MSG_NOSIGNAL) < 0)
			drop(p);
}

static int
receive(int fd, uint32_t mask, void *data)
{
	static char reply[IPC_REPLY_MAX + 1];
	char packet[IPC_REQUEST_MAX];
	struct ipc_request req;
	struct json j;
	ssize_t n;
	struct peer *p = data;
	int limit = 8192;

	/* Any extra data, hangup or error terminates a read-only stream. */
	if (p->subscribed)
		return drop(p);

	n = recv(fd, packet, sizeof(packet), MSG_TRUNC);
	if (n < 0 && (errno == EAGAIN || errno == EINTR))
		return 0;
	if (n <= 0)
		return drop(data);
	json_init(&j, reply, sizeof(reply));
	if (n > IPC_REQUEST_MAX || !ipc_parse(packet, (size_t)n, &req))
		json_printf(&j, "{\"ok\":false,\"error\":\"invalid_request\"}");
	else if (handler(&req, &j)) {
		static const char ready[] = "{\"ok\":true,\"event\":\"ready\"}";

		if (streams >= MAX_STREAMS) {
			json_printf(&j, "{\"ok\":false,\"error\":\"busy\"}");
		} else {
			if (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &limit, sizeof(limit))
					|| send(fd, ready, sizeof(ready) - 1, MSG_NOSIGNAL) < 0)
				return drop(p);
			wl_event_source_remove(p->timer);
			p->timer = NULL;
			p->subscribed = 1;
			streams++;
			return 0;
		}
	}
	if (j.failed) {
		json_init(&j, reply, sizeof(reply));
		json_printf(&j, "{\"ok\":false,\"error\":\"reply_too_large\"}");
	}
	/* SOCK_SEQPACKET sends atomically. Never queue data for a stalled reader. */
	if (send(fd, reply, j.len, MSG_NOSIGNAL) < 0 && errno == EMSGSIZE) {
		static const char error[] = "{\"ok\":false,\"error\":\"reply_too_large\"}";
		send(fd, error, sizeof(error) - 1, MSG_NOSIGNAL);
	}
	return drop(data);
}

static int
accept_peer(int fd, uint32_t mask, void *data)
{
	struct ucred cred;
	socklen_t size = sizeof(cred);
	struct peer *p;
	int client = accept4(fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);

	if (client < 0)
		return 0;
	for (p = peers; p < peers + MAX_PEERS && p->read; p++)
		;
	if (p == peers + MAX_PEERS || getsockopt(client, SOL_SOCKET, SO_PEERCRED,
			&cred, &size) || size != sizeof(cred) || cred.uid != geteuid()) {
		close(client);
		return 0;
	}
	p->fd = client;
	p->read = wl_event_loop_add_fd(event_loop, client, WL_EVENT_READABLE, receive, p);
	p->timer = wl_event_loop_add_timer(event_loop, drop, p);
	if (!p->read || !p->timer || wl_event_source_timer_update(p->timer, DEADLINE_MS))
		drop(p);
	return 0;
}

void
ipc_stop(void)
{
	struct stat st;
	struct peer *p;

	if (server < 0)
		return;
	for (p = peers; p < peers + MAX_PEERS; p++)
		if (p->read)
			drop(p);
	if (listener)
		wl_event_source_remove(listener);
	listener = NULL;
	close(server);
	server = -1;
	if (!lstat(address.sun_path, &st) && st.st_dev == bound.st_dev && st.st_ino == bound.st_ino)
		unlink(address.sun_path);
	bound = (struct stat){0};
}

int
ipc_start(struct wl_event_loop *loop, const char *display, IpcHandler handle)
{
	struct stat st;
	const char *dir = getenv("XDG_RUNTIME_DIR");
	int len;

	if (!dir || *dir != '/' || lstat(dir, &st) || !S_ISDIR(st.st_mode)
			|| st.st_uid != geteuid() || (st.st_mode & 0077))
		return 0;
	len = snprintf(address.sun_path, sizeof(address.sun_path), IPC_SOCKET_FMT, dir, display);
	if (len < 0 || (size_t)len >= sizeof(address.sun_path))
		return 0;

	server = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
	if (server < 0)
		return 0;
	/* The display lock belongs to this process. Reclaim only a stale
	 * same-user socket, never a regular file, symlink or active listener. */
	if (!lstat(address.sun_path, &st) && S_ISSOCK(st.st_mode) && st.st_uid == geteuid()) {
		int probe = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
		if (probe >= 0) {
			if (connect(probe, (struct sockaddr *)&address, sizeof(address)) < 0
					&& errno == ECONNREFUSED)
				unlink(address.sun_path);
			close(probe);
		}
	}
	if (bind(server, (struct sockaddr *)&address, sizeof(address))) {
		close(server);
		server = -1;
		return 0;
	}
	event_loop = loop;
	handler = handle;
	if (lstat(address.sun_path, &bound) || chmod(address.sun_path, 0600)
			|| listen(server, MAX_PEERS) || !(listener = wl_event_loop_add_fd(loop,
			server, WL_EVENT_READABLE, accept_peer, NULL))) {
		ipc_stop();
		return 0;
	}
	return 1;
}
#else
int
ipc_subscribed(void)
{
	return 0;
}

void
ipc_publish(void)
{
}

void
ipc_disconnect(void)
{
}

int
ipc_start(struct wl_event_loop *loop, const char *display, IpcHandler handle)
{
	return 0;
}

void
ipc_stop(void)
{
}
#endif
