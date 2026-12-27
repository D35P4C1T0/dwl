/*
 * Minimal native Wayland client for dwl headless smoke tests.
 *
 * Modes:
 *   --now-ms
 *       Print monotonic clock timestamp in milliseconds.
 *   --probe [--timeout-ms MS] [--expect-outputs N] [--require-global NAME]...
 *       Connect to WAYLAND_DISPLAY, perform a bounded roundtrip, and validate
 *       expected compositor globals and wl_output count.
 *   --ping [--timeout-ms MS]
 *       Connect to WAYLAND_DISPLAY, perform a bounded roundtrip, and exit.
 *   --window --app-id ID [--title TITLE] [--ready-file PATH]
 *            [--hold-ms MS] [--timeout-ms MS]
 *       Map a minimal SHM xdg_toplevel surface, signal readiness once
 *       committed, and stay alive until signaled, closed, or hold expires.
 *
 * Exit codes:
 *   0  success
 *   1  usage, timeout, protocol, or local runtime error
 *   2  failed to connect to Wayland display
 *   3  connected, but global or output validation failed (--probe)
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#include "xdg-shell-client-protocol.h"

#define DEFAULT_TIMEOUT_MS   5000
#define DEFAULT_WIN_WIDTH    64
#define DEFAULT_WIN_HEIGHT   64
#define MAX_WIN_DIM          4096
#define MAX_GLOBALS          256
#define MAX_REQUIRED_GLOBALS 64

static volatile sig_atomic_t stop_requested = 0;

struct global_entry {
	uint32_t name;
	uint32_t version;
	char *interface;
};

struct probe_state {
	struct global_entry globals[MAX_GLOBALS];
	size_t count;
	int output_count;
	int overflowed;
};

struct sync_state {
	int done;
};

struct shm_buf {
	struct wl_buffer *wl_buf;
	void *data;
	size_t size;
	int width;
	int height;
	int retired;
	struct shm_buf *next;
};

struct window_state {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct wl_shm *shm;
	struct xdg_wm_base *wm_base;
	struct wl_surface *surface;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	struct shm_buf *current_buf;
	struct shm_buf *retired_bufs;
	int pending_width;
	int pending_height;
	int configured;
	int mapped;
	int closed;
	int fatal_error;
};

static int64_t
now_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return -1;
	return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
}

static void
handle_signal(int signo)
{
	(void)signo;
	stop_requested = 1;
}

static void
install_signals(void)
{
	struct sigaction sa;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = handle_signal;
	sigemptyset(&sa.sa_mask);
	sa.sa_flags = 0;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
}

static int
parse_nonneg_int(const char *s, int *out)
{
	char *end = NULL;
	long val;

	if (!s || *s == '\0')
		return -1;
	errno = 0;
	val = strtol(s, &end, 10);
	if (errno != 0 || !end || *end != '\0' || val < 0 || val > INT_MAX)
		return -1;
	*out = (int)val;
	return 0;
}

static int
flush_display_timeout(struct wl_display *display, int64_t deadline_ms)
{
	int fd = wl_display_get_fd(display);
	struct pollfd pfd;
	int64_t rem;
	int ret;

	for (;;) {
		if (wl_display_flush(display) >= 0)
			return 0;
		if (errno != EAGAIN)
			return -1;
		rem = deadline_ms - now_ms();
		if (rem <= 0) {
			errno = ETIMEDOUT;
			return -1;
		}
		pfd.fd = fd;
		pfd.events = POLLOUT;
		pfd.revents = 0;
		ret = poll(&pfd, 1, rem > INT_MAX ? INT_MAX : (int)rem);
		if (ret < 0) {
			if (errno == EINTR)
				return -1;
			return -1;
		}
		if (ret == 0) {
			errno = ETIMEDOUT;
			return -1;
		}
	}
}

/*
 * Wait once for Wayland events until deadline_ms.
 * Returns:
 *   1  dispatched at least one event or read succeeded
 *   0  timed out or interrupted by signal
 *  -1  display or poll error
 */
static int
dispatch_until(struct wl_display *display, int64_t deadline_ms)
{
	int fd = wl_display_get_fd(display);
	struct pollfd pfd;
	int64_t rem;
	int ret;

	while (wl_display_prepare_read(display) != 0) {
		if (wl_display_dispatch_pending(display) < 0)
			return -1;
		if (stop_requested)
			return 0;
	}

	if (flush_display_timeout(display, deadline_ms) < 0) {
		wl_display_cancel_read(display);
		return (errno == ETIMEDOUT || errno == EINTR) ? 0 : -1;
	}

	rem = deadline_ms - now_ms();
	if (rem <= 0) {
		wl_display_cancel_read(display);
		return 0;
	}

	pfd.fd = fd;
	pfd.events = POLLIN;
	pfd.revents = 0;
	ret = poll(&pfd, 1, rem > INT_MAX ? INT_MAX : (int)rem);
	if (ret < 0) {
		wl_display_cancel_read(display);
		if (errno == EINTR)
			return 0;
		return -1;
	}
	if (ret == 0) {
		wl_display_cancel_read(display);
		return 0;
	}
	if (pfd.revents & POLLIN) {
		if (wl_display_read_events(display) < 0)
			return -1;
		if (wl_display_dispatch_pending(display) < 0)
			return -1;
		return 1;
	}
	wl_display_cancel_read(display);
	if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
		return -1;
	return 0;
}

static void
sync_callback_done(void *data, struct wl_callback *cb, uint32_t callback_data)
{
	struct sync_state *st = data;

	(void)callback_data;
	st->done = 1;
	wl_callback_destroy(cb);
}

static const struct wl_callback_listener sync_listener = {
	.done = sync_callback_done,
};

static int
roundtrip_timeout(struct wl_display *display, int timeout_ms)
{
	struct sync_state st = {0};
	struct wl_callback *cb;
	int64_t deadline = now_ms() + timeout_ms;
	int rc;

	cb = wl_display_sync(display);
	if (!cb)
		return -1;
	wl_callback_add_listener(cb, &sync_listener, &st);

	while (!st.done) {
		if (now_ms() >= deadline) {
			wl_callback_destroy(cb);
			errno = ETIMEDOUT;
			return -1;
		}
		rc = dispatch_until(display, deadline);
		if (rc < 0) {
			if (!st.done)
				wl_callback_destroy(cb);
			return -1;
		}
		if (stop_requested) {
			if (!st.done)
				wl_callback_destroy(cb);
			errno = EINTR;
			return -1;
		}
	}

	if (wl_display_get_error(display) != 0)
		return -1;
	return 0;
}

/* --- --probe mode --- */

static void
probe_registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version)
{
	struct probe_state *st = data;
	char *dup;

	(void)registry;
	if (strcmp(interface, "wl_output") == 0)
		st->output_count++;

	if (st->count >= MAX_GLOBALS) {
		st->overflowed = 1;
		return;
	}
	dup = malloc(strlen(interface) + 1);
	if (!dup) {
		st->overflowed = 1;
		return;
	}
	strcpy(dup, interface);
	st->globals[st->count].name = name;
	st->globals[st->count].version = version;
	st->globals[st->count].interface = dup;
	st->count++;
}

static void
probe_registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener probe_registry_listener = {
	.global = probe_registry_global,
	.global_remove = probe_registry_remove,
};

static int
probe_has_global(const struct probe_state *st, const char *name)
{
	size_t i;

	for (i = 0; i < st->count; i++) {
		if (strcmp(st->globals[i].interface, name) == 0)
			return 1;
	}
	return 0;
}

static int
run_probe(int timeout_ms, int expect_outputs,
		const char **required, size_t required_count)
{
	static const char *const default_required[] = {
		"wl_compositor",
		"wl_shm",
		"wl_seat",
		"wl_output",
		"xdg_wm_base",
		"zwlr_layer_shell_v1",
		"ext_session_lock_manager_v1",
	};
	struct wl_display *display;
	struct wl_registry *registry;
	struct probe_state st;
	const char *const *req_list = required_count > 0 ? required : default_required;
	size_t req_n = required_count > 0 ? required_count :
			sizeof(default_required) / sizeof(default_required[0]);
	size_t i;
	int missing = 0;
	int exit_code = 0;

	memset(&st, 0, sizeof(st));
	display = wl_display_connect(NULL);
	if (!display) {
		fprintf(stderr, "smoke-client: probe: failed to connect to Wayland display\n");
		return 2;
	}

	registry = wl_display_get_registry(display);
	if (!registry) {
		fprintf(stderr, "smoke-client: probe: failed to get wl_registry\n");
		wl_display_disconnect(display);
		return 1;
	}
	wl_registry_add_listener(registry, &probe_registry_listener, &st);

	if (roundtrip_timeout(display, timeout_ms) < 0) {
		fprintf(stderr, "smoke-client: probe: roundtrip failed: %s\n",
				strerror(errno));
		exit_code = 1;
		goto out;
	}

	if (st.overflowed) {
		fprintf(stderr, "smoke-client: probe: global table exceeded %d entries\n",
				MAX_GLOBALS);
		exit_code = 1;
		goto out;
	}

	for (i = 0; i < req_n; i++) {
		if (!probe_has_global(&st, req_list[i])) {
			fprintf(stderr, "smoke-client: probe: missing required global: %s\n",
					req_list[i]);
			missing++;
		}
	}

	if (expect_outputs >= 0 && st.output_count != expect_outputs) {
		fprintf(stderr, "smoke-client: probe: expected %d wl_output global(s), saw %d\n",
				expect_outputs, st.output_count);
		missing++;
	}

	if (missing > 0) {
		exit_code = 3;
	} else {
		printf("PROBE_OK globals=%zu outputs=%d\n", st.count, st.output_count);
		for (i = 0; i < st.count; i++) {
			printf("global %s v%u\n", st.globals[i].interface,
					st.globals[i].version);
		}
		fflush(stdout);
	}

out:
	for (i = 0; i < st.count; i++)
		free(st.globals[i].interface);
	wl_registry_destroy(registry);
	wl_display_disconnect(display);
	return exit_code;
}

/* --- --ping mode --- */

static int
run_ping(int timeout_ms)
{
	struct wl_display *display;

	display = wl_display_connect(NULL);
	if (!display) {
		fprintf(stderr, "smoke-client: ping: failed to connect to Wayland display\n");
		return 2;
	}

	if (roundtrip_timeout(display, timeout_ms) < 0) {
		fprintf(stderr, "smoke-client: ping: roundtrip failed: %s\n",
				strerror(errno));
		wl_display_disconnect(display);
		return 1;
	}

	printf("PING_OK\n");
	fflush(stdout);
	wl_display_disconnect(display);
	return 0;
}

/* --- --window mode --- */

static void
destroy_shm_buf(struct shm_buf *buf)
{
	if (!buf)
		return;
	if (buf->wl_buf)
		wl_buffer_destroy(buf->wl_buf);
	if (buf->data && buf->data != MAP_FAILED)
		munmap(buf->data, buf->size);
	free(buf);
}

static void
unlink_retired_buf(struct window_state *win, struct shm_buf *target)
{
	struct shm_buf **pp = &win->retired_bufs;

	while (*pp) {
		if (*pp == target) {
			*pp = target->next;
			destroy_shm_buf(target);
			return;
		}
		pp = &(*pp)->next;
	}
}

static void
buffer_release(void *data, struct wl_buffer *wl_buffer)
{
	struct window_state *win = data;
	struct shm_buf *cur = win->retired_bufs;

	while (cur) {
		struct shm_buf *next = cur->next;
		if (cur->wl_buf == wl_buffer && cur->retired) {
			unlink_retired_buf(win, cur);
			return;
		}
		cur = next;
	}
}

static const struct wl_buffer_listener buffer_listener = {
	.release = buffer_release,
};

static struct shm_buf *
create_shm_buf(struct window_state *win, int width, int height)
{
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	char path[PATH_MAX];
	int n;
	int fd;
	size_t stride;
	size_t size;
	void *data;
	struct wl_shm_pool *pool;
	struct wl_buffer *wl_buf;
	struct shm_buf *buf;
	uint32_t *pixels;
	size_t i, npixels;
	int rc;

	if (!runtime_dir || runtime_dir[0] == '\0') {
		fprintf(stderr, "smoke-client: XDG_RUNTIME_DIR is not set\n");
		return NULL;
	}
	if (width <= 0 || height <= 0 || width > MAX_WIN_DIM || height > MAX_WIN_DIM) {
		fprintf(stderr, "smoke-client: invalid buffer dimensions %dx%d\n",
				width, height);
		return NULL;
	}

	n = snprintf(path, sizeof(path), "%s/dwl-smoke-shm-XXXXXX", runtime_dir);
	if (n < 0 || (size_t)n >= sizeof(path)) {
		fprintf(stderr, "smoke-client: XDG_RUNTIME_DIR path too long\n");
		return NULL;
	}

	fd = mkstemp(path);
	if (fd < 0) {
		fprintf(stderr, "smoke-client: mkstemp failed: %s\n", strerror(errno));
		return NULL;
	}
	/* Unlink immediately so no backing file can leak on crash or SIGKILL. */
	unlink(path);

	stride = (size_t)width * 4;
	size = stride * (size_t)height;
	do {
		rc = ftruncate(fd, (off_t)size);
	} while (rc < 0 && errno == EINTR);
	if (rc < 0) {
		fprintf(stderr, "smoke-client: ftruncate failed: %s\n", strerror(errno));
		close(fd);
		return NULL;
	}

	data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (data == MAP_FAILED) {
		fprintf(stderr, "smoke-client: mmap failed: %s\n", strerror(errno));
		close(fd);
		return NULL;
	}

	pixels = data;
	npixels = (size_t)width * (size_t)height;
	for (i = 0; i < npixels; i++)
		pixels[i] = 0xff336699u;

	pool = wl_shm_create_pool(win->shm, fd, (int32_t)size);
	close(fd);
	if (!pool) {
		fprintf(stderr, "smoke-client: wl_shm_create_pool failed\n");
		munmap(data, size);
		return NULL;
	}

	wl_buf = wl_shm_pool_create_buffer(pool, 0, width, height,
			(int32_t)stride, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	if (!wl_buf) {
		fprintf(stderr, "smoke-client: wl_shm_pool_create_buffer failed\n");
		munmap(data, size);
		return NULL;
	}

	buf = calloc(1, sizeof(*buf));
	if (!buf) {
		wl_buffer_destroy(wl_buf);
		munmap(data, size);
		return NULL;
	}
	buf->wl_buf = wl_buf;
	buf->data = data;
	buf->size = size;
	buf->width = width;
	buf->height = height;
	wl_buffer_add_listener(wl_buf, &buffer_listener, win);
	return buf;
}

static void
wm_base_ping(void *data, struct xdg_wm_base *wm_base, uint32_t serial)
{
	(void)data;
	xdg_wm_base_pong(wm_base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
	.ping = wm_base_ping,
};

static void
xdg_surface_configure(void *data, struct xdg_surface *xdg_surface, uint32_t serial)
{
	struct window_state *win = data;
	int width = win->pending_width > 0 ? win->pending_width : DEFAULT_WIN_WIDTH;
	int height = win->pending_height > 0 ? win->pending_height : DEFAULT_WIN_HEIGHT;
	struct shm_buf *next_buf;

	if (width > MAX_WIN_DIM)
		width = MAX_WIN_DIM;
	if (height > MAX_WIN_DIM)
		height = MAX_WIN_DIM;

	xdg_surface_ack_configure(xdg_surface, serial);
	win->configured = 1;

	if (!win->current_buf || win->current_buf->width != width ||
			win->current_buf->height != height) {
		next_buf = create_shm_buf(win, width, height);
		if (!next_buf) {
			win->fatal_error = 1;
			return;
		}
		if (win->current_buf) {
			win->current_buf->retired = 1;
			win->current_buf->next = win->retired_bufs;
			win->retired_bufs = win->current_buf;
		}
		win->current_buf = next_buf;
	}

	wl_surface_attach(win->surface, win->current_buf->wl_buf, 0, 0);
	wl_surface_damage(win->surface, 0, 0, width, height);
	wl_surface_commit(win->surface);
	win->mapped = 1;
}

static const struct xdg_surface_listener xdg_surface_listener = {
	.configure = xdg_surface_configure,
};

static void
xdg_toplevel_configure(void *data, struct xdg_toplevel *toplevel,
		int32_t width, int32_t height, struct wl_array *states)
{
	struct window_state *win = data;

	(void)toplevel;
	(void)states;
	win->pending_width = width;
	win->pending_height = height;
}

static void
xdg_toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
	struct window_state *win = data;

	(void)toplevel;
	win->closed = 1;
}

static const struct xdg_toplevel_listener xdg_toplevel_listener = {
	.configure = xdg_toplevel_configure,
	.close = xdg_toplevel_close,
};

static void
window_registry_global(void *data, struct wl_registry *registry,
		uint32_t name, const char *interface, uint32_t version)
{
	struct window_state *win = data;

	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		uint32_t v = version < 4 ? version : 4;
		win->compositor = wl_registry_bind(registry, name,
				&wl_compositor_interface, v);
	} else if (strcmp(interface, wl_shm_interface.name) == 0) {
		win->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
	} else if (strcmp(interface, xdg_wm_base_interface.name) == 0) {
		win->wm_base = wl_registry_bind(registry, name,
				&xdg_wm_base_interface, 1);
		xdg_wm_base_add_listener(win->wm_base, &wm_base_listener, win);
	}
}

static void
window_registry_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener window_registry_listener = {
	.global = window_registry_global,
	.global_remove = window_registry_remove,
};

static int
write_ready_file(const char *path, const char *app_id, int width, int height)
{
	char tmp_path[PATH_MAX];
	int n;
	int fd;
	FILE *fp;

	n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.XXXXXX", path);
	if (n < 0 || (size_t)n >= sizeof(tmp_path))
		return -1;

	fd = mkstemp(tmp_path);
	if (fd < 0)
		return -1;
	fp = fdopen(fd, "w");
	if (!fp) {
		close(fd);
		unlink(tmp_path);
		return -1;
	}
	fprintf(fp, "mapped app_id=%s width=%d height=%d\n", app_id, width, height);
	if (fclose(fp) != 0) {
		unlink(tmp_path);
		return -1;
	}
	if (rename(tmp_path, path) != 0) {
		unlink(tmp_path);
		return -1;
	}
	return 0;
}

static void
cleanup_window(struct window_state *win)
{
	struct shm_buf *cur;

	if (win->toplevel)
		xdg_toplevel_destroy(win->toplevel);
	if (win->xdg_surface)
		xdg_surface_destroy(win->xdg_surface);
	if (win->surface)
		wl_surface_destroy(win->surface);

	destroy_shm_buf(win->current_buf);
	win->current_buf = NULL;
	cur = win->retired_bufs;
	while (cur) {
		struct shm_buf *next = cur->next;
		destroy_shm_buf(cur);
		cur = next;
	}
	win->retired_bufs = NULL;

	if (win->wm_base)
		xdg_wm_base_destroy(win->wm_base);
	if (win->shm)
		wl_shm_destroy(win->shm);
	if (win->compositor)
		wl_compositor_destroy(win->compositor);
	if (win->registry)
		wl_registry_destroy(win->registry);

	if (win->display) {
		if (wl_display_get_error(win->display) == 0 && !win->fatal_error) {
			/* Flush object destruction cleanly before disconnecting. */
			stop_requested = 0;
			(void)roundtrip_timeout(win->display, 1000);
		}
		wl_display_disconnect(win->display);
	}
}

static int
run_window(const char *app_id, const char *title, const char *ready_file,
		int hold_ms, int timeout_ms)
{
	struct window_state win;
	int64_t deadline;
	int64_t hold_deadline;
	int exit_code = 0;

	memset(&win, 0, sizeof(win));
	install_signals();

	win.display = wl_display_connect(NULL);
	if (!win.display) {
		fprintf(stderr, "smoke-client: window: failed to connect to Wayland display\n");
		return 2;
	}

	win.registry = wl_display_get_registry(win.display);
	if (!win.registry) {
		fprintf(stderr, "smoke-client: window: failed to get wl_registry\n");
		exit_code = 1;
		goto out;
	}
	wl_registry_add_listener(win.registry, &window_registry_listener, &win);

	if (roundtrip_timeout(win.display, timeout_ms) < 0) {
		fprintf(stderr, "smoke-client: window: initial roundtrip failed: %s\n",
				strerror(errno));
		exit_code = 1;
		goto out;
	}

	if (!win.compositor || !win.shm || !win.wm_base) {
		fprintf(stderr, "smoke-client: window: missing required interfaces "
				"(compositor=%d shm=%d xdg_wm_base=%d)\n",
				win.compositor != NULL, win.shm != NULL, win.wm_base != NULL);
		exit_code = 3;
		goto out;
	}

	win.surface = wl_compositor_create_surface(win.compositor);
	if (!win.surface) {
		fprintf(stderr, "smoke-client: window: failed to create wl_surface\n");
		exit_code = 1;
		goto out;
	}
	win.xdg_surface = xdg_wm_base_get_xdg_surface(win.wm_base, win.surface);
	if (!win.xdg_surface) {
		fprintf(stderr, "smoke-client: window: failed to create xdg_surface\n");
		exit_code = 1;
		goto out;
	}
	xdg_surface_add_listener(win.xdg_surface, &xdg_surface_listener, &win);
	win.toplevel = xdg_surface_get_toplevel(win.xdg_surface);
	if (!win.toplevel) {
		fprintf(stderr, "smoke-client: window: failed to create xdg_toplevel\n");
		exit_code = 1;
		goto out;
	}
	xdg_toplevel_add_listener(win.toplevel, &xdg_toplevel_listener, &win);

	xdg_toplevel_set_app_id(win.toplevel, app_id);
	xdg_toplevel_set_title(win.toplevel, title ? title : app_id);
	wl_surface_commit(win.surface);

	deadline = now_ms() + timeout_ms;
	while (!win.mapped && !win.closed && !win.fatal_error && !stop_requested) {
		if (now_ms() >= deadline) {
			fprintf(stderr, "smoke-client: window: timed out waiting for configure\n");
			exit_code = 1;
			goto out;
		}
		if (dispatch_until(win.display, deadline) < 0) {
			fprintf(stderr, "smoke-client: window: Wayland error before map\n");
			exit_code = 1;
			goto out;
		}
	}

	if (win.fatal_error || !win.mapped) {
		fprintf(stderr, "smoke-client: window: failed to map surface\n");
		exit_code = 1;
		goto out;
	}

	if (roundtrip_timeout(win.display, timeout_ms) < 0) {
		fprintf(stderr, "smoke-client: window: post-commit roundtrip failed: %s\n",
				strerror(errno));
		exit_code = 1;
		goto out;
	}

	if (ready_file) {
		if (write_ready_file(ready_file, app_id, win.current_buf->width,
				win.current_buf->height) < 0) {
			fprintf(stderr, "smoke-client: window: failed to write ready file %s: %s\n",
					ready_file, strerror(errno));
			exit_code = 1;
			goto out;
		}
	}
	printf("MAPPED app_id=%s width=%d height=%d\n", app_id,
			win.current_buf->width, win.current_buf->height);
	fflush(stdout);

	if (hold_ms >= 0) {
		hold_deadline = now_ms() + hold_ms;
	} else {
		hold_deadline = now_ms() + timeout_ms;
	}

	while (!stop_requested && !win.closed && !win.fatal_error) {
		int64_t now = now_ms();
		int64_t step_deadline;
		int rc;

		if (now >= hold_deadline)
			break;
		step_deadline = now + 200;
		if (step_deadline > hold_deadline)
			step_deadline = hold_deadline;
		rc = dispatch_until(win.display, step_deadline);
		if (rc < 0) {
			fprintf(stderr, "smoke-client: window: compositor disconnected unexpectedly\n");
			exit_code = 1;
			goto out;
		}
	}

out:
	cleanup_window(&win);
	return exit_code;
}

static void
usage(const char *argv0)
{
	fprintf(stderr,
		"usage:\n"
		"  %s --now-ms\n"
		"  %s --probe [--timeout-ms MS] [--expect-outputs N] [--require-global NAME]...\n"
		"  %s --ping [--timeout-ms MS]\n"
		"  %s --window --app-id ID [--title TITLE] [--ready-file PATH] [--hold-ms MS] [--timeout-ms MS]\n",
		argv0, argv0, argv0, argv0);
}

int
main(int argc, char *argv[])
{
	enum { MODE_NONE, MODE_NOW_MS, MODE_PROBE, MODE_PING, MODE_WINDOW } mode = MODE_NONE;
	const char *app_id = NULL;
	const char *title = NULL;
	const char *ready_file = NULL;
	const char *required[MAX_REQUIRED_GLOBALS];
	size_t required_count = 0;
	int expect_outputs = 1;
	int timeout_ms = DEFAULT_TIMEOUT_MS;
	int hold_ms = -1;
	int i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--now-ms") == 0) {
			mode = MODE_NOW_MS;
		} else if (strcmp(argv[i], "--probe") == 0) {
			mode = MODE_PROBE;
		} else if (strcmp(argv[i], "--ping") == 0) {
			mode = MODE_PING;
		} else if (strcmp(argv[i], "--window") == 0) {
			mode = MODE_WINDOW;
		} else if (strcmp(argv[i], "--app-id") == 0 && i + 1 < argc) {
			app_id = argv[++i];
		} else if (strcmp(argv[i], "--title") == 0 && i + 1 < argc) {
			title = argv[++i];
		} else if (strcmp(argv[i], "--ready-file") == 0 && i + 1 < argc) {
			ready_file = argv[++i];
		} else if (strcmp(argv[i], "--require-global") == 0 && i + 1 < argc) {
			if (required_count >= MAX_REQUIRED_GLOBALS) {
				fprintf(stderr, "smoke-client: too many --require-global arguments\n");
				return 1;
			}
			required[required_count++] = argv[++i];
		} else if (strcmp(argv[i], "--expect-outputs") == 0 && i + 1 < argc) {
			if (parse_nonneg_int(argv[++i], &expect_outputs) < 0) {
				fprintf(stderr, "smoke-client: invalid --expect-outputs value\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--timeout-ms") == 0 && i + 1 < argc) {
			if (parse_nonneg_int(argv[++i], &timeout_ms) < 0 || timeout_ms == 0) {
				fprintf(stderr, "smoke-client: invalid --timeout-ms value\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--hold-ms") == 0 && i + 1 < argc) {
			if (parse_nonneg_int(argv[++i], &hold_ms) < 0) {
				fprintf(stderr, "smoke-client: invalid --hold-ms value\n");
				return 1;
			}
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "smoke-client: unknown or incomplete option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	switch (mode) {
	case MODE_NOW_MS: {
		int64_t t = now_ms();
		if (t < 0) {
			fprintf(stderr, "smoke-client: clock_gettime failed: %s\n", strerror(errno));
			return 1;
		}
		printf("%lld\n", (long long)t);
		return 0;
	}
	case MODE_PROBE:
		return run_probe(timeout_ms, expect_outputs, required, required_count);
	case MODE_PING:
		return run_ping(timeout_ms);
	case MODE_WINDOW:
		if (!app_id || app_id[0] == '\0') {
			fprintf(stderr, "smoke-client: --window requires --app-id\n");
			usage(argv[0]);
			return 1;
		}
		return run_window(app_id, title, ready_file, hold_ms, timeout_ms);
	case MODE_NONE:
	default:
		usage(argv[0]);
		return 1;
	}
}
