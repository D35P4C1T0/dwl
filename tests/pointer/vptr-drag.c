/*
 * Minimal Wayland virtual keyboard + virtual pointer drag client (C1d).
 * See LICENSE file for copyright and license details.
 *
 * Performs one modifier + pointer drag between absolute coordinates in a
 * given extent (default 1280x720) against an explicit private test socket.
 * Never reads ambient WAYLAND_DISPLAY / XDG_RUNTIME_DIR or host /run/user sockets.
 *
 * Usage:
 *   vptr-drag --socket /abs/private/dir/wayland-0 --button left|right
 *             --from X0,Y0 --to X1,Y1
 *             [--mods alt+ctrl|alt|ctrl|shift|none]
 *             [--extent WxH] [--steps N] [--wait-release] [--timeout-ms MS]
 *
 * Exit codes:
 *   0  success
 *   1  usage, safety rejection, timeout, protocol, or runtime error
 *   2  failed to connect to the explicit Wayland socket
 *   3  connected, but required globals missing
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"

#define DEFAULT_TIMEOUT_MS 5000
#define DEFAULT_EXTENT_W   1280
#define DEFAULT_EXTENT_H   720
#define DEFAULT_STEPS      4

struct sync_state {
	int done;
};

struct drag_app {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_seat *seat;
	struct wl_output *output;
	struct zwp_virtual_keyboard_manager_v1 *vk_mgr;
	struct zwlr_virtual_pointer_manager_v1 *vp_mgr;
	uint32_t vp_mgr_version;
	struct zwp_virtual_keyboard_v1 *vk;
	struct zwlr_virtual_pointer_v1 *vp;
};

static int64_t
now_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
		return -1;
	return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
}

static int
parse_uint_range(const char *s, int min_v, int max_v, int *out)
{
	char *end = NULL;
	long v;

	if (!s || !*s)
		return -1;
	errno = 0;
	v = strtol(s, &end, 10);
	if (errno != 0 || !end || *end != '\0' || v < min_v || v > max_v)
		return -1;
	*out = (int)v;
	return 0;
}

static int
parse_pair(const char *s, char sep, int min_v, int max_v, int *a_out, int *b_out)
{
	const char *p = strchr(s, sep);
	char buf[32];
	size_t len;

	if (!p || strchr(p + 1, sep))
		return -1;
	len = (size_t)(p - s);
	if (len == 0 || len >= sizeof(buf))
		return -1;
	memcpy(buf, s, len);
	buf[len] = '\0';
	if (parse_uint_range(buf, min_v, max_v, a_out) < 0)
		return -1;
	if (parse_uint_range(p + 1, min_v, max_v, b_out) < 0)
		return -1;
	return 0;
}

static void
sync_done(void *data, struct wl_callback *cb, uint32_t serial)
{
	struct sync_state *st = data;

	(void)serial;
	st->done = 1;
	wl_callback_destroy(cb);
}

static const struct wl_callback_listener sync_listener = {
	.done = sync_done,
};

static int
roundtrip_timeout(struct wl_display *display, int timeout_ms)
{
	struct sync_state st = {0};
	struct wl_callback *cb;
	struct pollfd pfd;
	int64_t deadline = now_ms() + timeout_ms;
	int fd = wl_display_get_fd(display);

	cb = wl_display_sync(display);
	if (!cb)
		return -1;
	wl_callback_add_listener(cb, &sync_listener, &st);

	while (!st.done) {
		int64_t rem;
		int ret;

		while (wl_display_prepare_read(display) != 0) {
			if (wl_display_dispatch_pending(display) < 0)
				goto fail;
		}
		while (wl_display_flush(display) < 0) {
			if (errno != EAGAIN) {
				wl_display_cancel_read(display);
				goto fail;
			}
			rem = deadline - now_ms();
			if (rem <= 0) {
				wl_display_cancel_read(display);
				errno = ETIMEDOUT;
				goto fail;
			}
			pfd.fd = fd;
			pfd.events = POLLOUT;
			pfd.revents = 0;
			if (poll(&pfd, 1, rem > INT_MAX ? INT_MAX : (int)rem) <= 0) {
				wl_display_cancel_read(display);
				errno = ETIMEDOUT;
				goto fail;
			}
		}
		if (st.done) {
			wl_display_cancel_read(display);
			break;
		}
		rem = deadline - now_ms();
		if (rem <= 0) {
			wl_display_cancel_read(display);
			errno = ETIMEDOUT;
			goto fail;
		}
		pfd.fd = fd;
		pfd.events = POLLIN;
		pfd.revents = 0;
		ret = poll(&pfd, 1, rem > INT_MAX ? INT_MAX : (int)rem);
		if (ret <= 0 || !(pfd.revents & POLLIN)) {
			wl_display_cancel_read(display);
			if (ret == 0)
				errno = ETIMEDOUT;
			goto fail;
		}
		if (wl_display_read_events(display) < 0 ||
				wl_display_dispatch_pending(display) < 0)
			goto fail;
	}

	return wl_display_get_error(display) == 0 ? 0 : -1;

fail:
	if (!st.done)
		wl_callback_destroy(cb);
	return -1;
}

static void
registry_global(void *data, struct wl_registry *reg,
		uint32_t name, const char *iface, uint32_t version)
{
	struct drag_app *app = data;

	if (!app->seat && strcmp(iface, wl_seat_interface.name) == 0) {
		app->seat = wl_registry_bind(reg, name, &wl_seat_interface, 1);
	} else if (!app->output && strcmp(iface, wl_output_interface.name) == 0) {
		app->output = wl_registry_bind(reg, name, &wl_output_interface, 1);
	} else if (!app->vk_mgr &&
			strcmp(iface, zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
		app->vk_mgr = wl_registry_bind(reg, name,
				&zwp_virtual_keyboard_manager_v1_interface, 1);
	} else if (!app->vp_mgr &&
			strcmp(iface, zwlr_virtual_pointer_manager_v1_interface.name) == 0) {
		uint32_t v = version >= 2 ? 2 : 1;
		app->vp_mgr = wl_registry_bind(reg, name,
				&zwlr_virtual_pointer_manager_v1_interface, v);
		app->vp_mgr_version = v;
	}
}

static void
registry_remove(void *data, struct wl_registry *reg, uint32_t name)
{
	(void)data;
	(void)reg;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_remove,
};

static int
validate_private_socket(const char *sock_path,
		char *dir_out, size_t dir_sz,
		char *name_out, size_t name_sz)
{
	const char *slash;
	size_t dir_len, name_len;
	struct stat st_dir, st_sock;

	if (!sock_path || sock_path[0] != '/') {
		fprintf(stderr, "vptr-drag: --socket must be an absolute path\n");
		return -1;
	}
	slash = strrchr(sock_path, '/');
	if (!slash || slash == sock_path || slash[1] == '\0') {
		fprintf(stderr, "vptr-drag: invalid --socket path '%s'\n", sock_path);
		return -1;
	}
	dir_len = (size_t)(slash - sock_path);
	name_len = strlen(slash + 1);
	if (dir_len >= dir_sz || name_len >= name_sz) {
		fprintf(stderr, "vptr-drag: --socket path too long\n");
		return -1;
	}
	memcpy(dir_out, sock_path, dir_len);
	dir_out[dir_len] = '\0';
	memcpy(name_out, slash + 1, name_len + 1);

	if (strncmp(dir_out, "/run/user/", 10) == 0 || strcmp(dir_out, "/run/user") == 0) {
		fprintf(stderr, "vptr-drag: refusing host runtime directory '%s'\n", dir_out);
		return -1;
	}
	if (stat(dir_out, &st_dir) != 0 || !S_ISDIR(st_dir.st_mode)) {
		fprintf(stderr, "vptr-drag: socket directory missing: %s\n", dir_out);
		return -1;
	}
	if (st_dir.st_uid != geteuid() || (st_dir.st_mode & 0077) != 0) {
		fprintf(stderr, "vptr-drag: socket directory must be user-owned mode 0700: %s\n",
				dir_out);
		return -1;
	}
	if (stat(sock_path, &st_sock) != 0 || !S_ISSOCK(st_sock.st_mode)) {
		fprintf(stderr, "vptr-drag: not a Unix socket: %s\n", sock_path);
		return -1;
	}
	return 0;
}

static int
write_all(int fd, const char *buf, size_t len)
{
	while (len > 0) {
		ssize_t n = write(fd, buf, len);
		if (n < 0) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		buf += (size_t)n;
		len -= (size_t)n;
	}
	return 0;
}

static int
upload_keymap(struct zwp_virtual_keyboard_v1 *vk,
		struct xkb_keymap *keymap, const char *runtime_dir)
{
	char path[PATH_MAX];
	char *str;
	size_t size;
	int fd, n;

	n = snprintf(path, sizeof(path), "%s/dwl-vptr-keymap-XXXXXX", runtime_dir);
	if (n < 0 || (size_t)n >= sizeof(path)) {
		fprintf(stderr, "vptr-drag: runtime dir path too long\n");
		return -1;
	}
	str = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
	if (!str) {
		fprintf(stderr, "vptr-drag: xkb_keymap_get_as_string failed\n");
		return -1;
	}
	size = strlen(str) + 1;

	fd = mkstemp(path);
	if (fd < 0) {
		fprintf(stderr, "vptr-drag: mkstemp failed: %s\n", strerror(errno));
		free(str);
		return -1;
	}
	unlink(path);

	if (write_all(fd, str, size) < 0) {
		fprintf(stderr, "vptr-drag: write keymap failed: %s\n", strerror(errno));
		close(fd);
		free(str);
		return -1;
	}
	free(str);

	zwp_virtual_keyboard_v1_keymap(vk, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1,
			fd, (uint32_t)size);
	close(fd);
	return 0;
}

static uint32_t
mod_bit(struct xkb_keymap *keymap, const char *name)
{
	xkb_mod_index_t idx = xkb_keymap_mod_get_index(keymap, name);

	if (idx == XKB_MOD_INVALID || idx >= 32)
		return 0;
	return 1u << idx;
}

static int
parse_mods(struct xkb_keymap *keymap, const char *spec, uint32_t *mods_out)
{
	char buf[64];
	char *tok, *save = NULL;
	uint32_t mods = 0;

	if (!spec || strcmp(spec, "none") == 0) {
		*mods_out = 0;
		return 0;
	}
	if (strlen(spec) >= sizeof(buf))
		return -1;
	strcpy(buf, spec);

	for (tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save)) {
		uint32_t bit = 0;
		if (strcmp(tok, "alt") == 0)
			bit = mod_bit(keymap, XKB_MOD_NAME_ALT);
		else if (strcmp(tok, "ctrl") == 0)
			bit = mod_bit(keymap, XKB_MOD_NAME_CTRL);
		else if (strcmp(tok, "shift") == 0)
			bit = mod_bit(keymap, XKB_MOD_NAME_SHIFT);
		else if (strcmp(tok, "super") == 0 || strcmp(tok, "logo") == 0)
			bit = mod_bit(keymap, XKB_MOD_NAME_LOGO);
		if (bit == 0)
			return -1;
		mods |= bit;
	}
	*mods_out = mods;
	return 0;
}

static void
cleanup_app(struct drag_app *app, int timeout_ms)
{
	if (app->vp)
		zwlr_virtual_pointer_v1_destroy(app->vp);
	if (app->vk)
		zwp_virtual_keyboard_v1_destroy(app->vk);
	if (app->vp_mgr)
		zwlr_virtual_pointer_manager_v1_destroy(app->vp_mgr);
	if (app->vk_mgr)
		zwp_virtual_keyboard_manager_v1_destroy(app->vk_mgr);
	if (app->output)
		wl_output_destroy(app->output);
	if (app->seat)
		wl_seat_destroy(app->seat);
	if (app->registry)
		wl_registry_destroy(app->registry);
	if (app->display) {
		if (wl_display_get_error(app->display) == 0)
			(void)roundtrip_timeout(app->display,
					timeout_ms < 1000 ? timeout_ms : 1000);
		wl_display_disconnect(app->display);
	}
}

static void
usage(const char *argv0)
{
	fprintf(stderr,
		"usage: %s --socket /abs/private/dir/wayland-N --button left|right\n"
		"          --from X0,Y0 --to X1,Y1 [--mods alt+ctrl|alt|none]\n"
		"          [--extent WxH] [--steps N] [--wait-release] [--timeout-ms MS]\n",
		argv0);
}

int
main(int argc, char *argv[])
{
	static const struct xkb_rule_names rules = {
		.rules = "evdev",
		.model = "pc105",
		.layout = "us",
	};
	struct drag_app app = {0};
	struct xkb_context *ctx = NULL;
	struct xkb_keymap *keymap = NULL;
	const char *sock_path = NULL;
	const char *button_str = NULL;
	const char *mods_str = "alt+ctrl";
	const char *from_str = NULL;
	const char *to_str = NULL;
	char runtime_dir[PATH_MAX];
	char sock_name[256];
	int ext_w = DEFAULT_EXTENT_W, ext_h = DEFAULT_EXTENT_H;
	int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	int steps = DEFAULT_STEPS, wait_release = 0;
	int timeout_ms = DEFAULT_TIMEOUT_MS;
	uint32_t btn_code = 0;
	uint32_t mods = 0;
	uint32_t ts = 1;
	int i, rc = 0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
			sock_path = argv[++i];
		} else if (strcmp(argv[i], "--button") == 0 && i + 1 < argc) {
			button_str = argv[++i];
		} else if (strcmp(argv[i], "--from") == 0 && i + 1 < argc) {
			from_str = argv[++i];
		} else if (strcmp(argv[i], "--to") == 0 && i + 1 < argc) {
			to_str = argv[++i];
		} else if (strcmp(argv[i], "--mods") == 0 && i + 1 < argc) {
			mods_str = argv[++i];
		} else if (strcmp(argv[i], "--extent") == 0 && i + 1 < argc) {
			if (parse_pair(argv[++i], 'x', 1, 16384, &ext_w, &ext_h) < 0) {
				fprintf(stderr, "vptr-drag: invalid --extent\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--wait-release") == 0) {
			wait_release = 1;
		} else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc) {
			if (parse_uint_range(argv[++i], 1, 1000, &steps) < 0) {
				fprintf(stderr, "vptr-drag: invalid --steps\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--timeout-ms") == 0 && i + 1 < argc) {
			if (parse_uint_range(argv[++i], 1, INT_MAX, &timeout_ms) < 0) {
				fprintf(stderr, "vptr-drag: invalid --timeout-ms\n");
				return 1;
			}
		} else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			usage(argv[0]);
			return 0;
		} else {
			fprintf(stderr, "vptr-drag: unknown or incomplete option: %s\n", argv[i]);
			usage(argv[0]);
			return 1;
		}
	}

	if (!sock_path || !button_str || !from_str || !to_str) {
		usage(argv[0]);
		return 1;
	}
	if (strcmp(button_str, "left") == 0) {
		btn_code = BTN_LEFT;
	} else if (strcmp(button_str, "right") == 0) {
		btn_code = BTN_RIGHT;
	} else {
		fprintf(stderr, "vptr-drag: --button must be 'left' or 'right'\n");
		return 1;
	}
	if (parse_pair(from_str, ',', 0, INT_MAX, &x0, &y0) < 0 ||
			x0 > ext_w || y0 > ext_h) {
		fprintf(stderr, "vptr-drag: --from '%s' out of extent %dx%d\n",
				from_str, ext_w, ext_h);
		return 1;
	}
	if (parse_pair(to_str, ',', 0, INT_MAX, &x1, &y1) < 0 ||
			x1 > ext_w || y1 > ext_h) {
		fprintf(stderr, "vptr-drag: --to '%s' out of extent %dx%d\n",
				to_str, ext_w, ext_h);
		return 1;
	}
	if (validate_private_socket(sock_path, runtime_dir, sizeof(runtime_dir),
			sock_name, sizeof(sock_name)) < 0)
		return 1;

	/* Connect strictly to the explicit private socket; ignore inherited host env. */
	unsetenv("WAYLAND_SOCKET");
	unsetenv("WAYLAND_DISPLAY");
	if (setenv("XDG_RUNTIME_DIR", runtime_dir, 1) != 0) {
		fprintf(stderr, "vptr-drag: setenv XDG_RUNTIME_DIR failed\n");
		return 1;
	}

	app.display = wl_display_connect(sock_name);
	if (!app.display) {
		fprintf(stderr, "vptr-drag: failed to connect to %s\n", sock_path);
		return 2;
	}
	app.registry = wl_display_get_registry(app.display);
	if (!app.registry) {
		fprintf(stderr, "vptr-drag: wl_display_get_registry failed\n");
		rc = 1;
		goto out;
	}
	wl_registry_add_listener(app.registry, &registry_listener, &app);

	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vptr-drag: initial roundtrip failed: %s\n", strerror(errno));
		rc = 1;
		goto out;
	}
	if (!app.seat || !app.vk_mgr || !app.vp_mgr) {
		fprintf(stderr, "vptr-drag: missing globals (seat=%d vk_mgr=%d vp_mgr=%d)\n",
				app.seat != NULL, app.vk_mgr != NULL, app.vp_mgr != NULL);
		rc = 3;
		goto out;
	}

	ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!ctx) {
		fprintf(stderr, "vptr-drag: xkb_context_new failed\n");
		rc = 1;
		goto out;
	}
	keymap = xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!keymap) {
		fprintf(stderr, "vptr-drag: xkb_keymap_new_from_names failed\n");
		rc = 1;
		goto out;
	}
	if (parse_mods(keymap, mods_str, &mods) < 0) {
		fprintf(stderr, "vptr-drag: invalid --mods '%s'\n", mods_str);
		rc = 1;
		goto out;
	}

	app.vk = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(app.vk_mgr, app.seat);
	if (!app.vk) {
		fprintf(stderr, "vptr-drag: create_virtual_keyboard failed\n");
		rc = 1;
		goto out;
	}
	if (upload_keymap(app.vk, keymap, runtime_dir) < 0) {
		rc = 1;
		goto out;
	}

	if (app.vp_mgr_version >= 2 && app.output) {
		app.vp = zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(
				app.vp_mgr, app.seat, app.output);
	} else {
		app.vp = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(
				app.vp_mgr, app.seat);
	}
	if (!app.vp) {
		fprintf(stderr, "vptr-drag: create_virtual_pointer failed\n");
		rc = 1;
		goto out;
	}
	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vptr-drag: setup roundtrip failed: %s\n", strerror(errno));
		rc = 1;
		goto out;
	}

	/* Move pointer to start coordinate, depress modifiers, press button. */
	zwlr_virtual_pointer_v1_motion_absolute(app.vp, ts++,
			(uint32_t)x0, (uint32_t)y0, (uint32_t)ext_w, (uint32_t)ext_h);
	zwlr_virtual_pointer_v1_frame(app.vp);
	zwp_virtual_keyboard_v1_modifiers(app.vk, mods, 0, 0, 0);
	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vptr-drag: start roundtrip failed\n");
		rc = 1;
		goto out;
	}

	zwlr_virtual_pointer_v1_button(app.vp, ts++, btn_code,
			WL_POINTER_BUTTON_STATE_PRESSED);
	zwlr_virtual_pointer_v1_frame(app.vp);
	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vptr-drag: press roundtrip failed\n");
		rc = 1;
		goto out;
	}

	/* Drag smoothly in absolute coordinates from (x0,y0) to (x1,y1). */
	for (i = 1; i <= steps; i++) {
		int x = x0 + ((x1 - x0) * i) / steps;
		int y = y0 + ((y1 - y0) * i) / steps;
		zwlr_virtual_pointer_v1_motion_absolute(app.vp, ts++,
				(uint32_t)x, (uint32_t)y, (uint32_t)ext_w, (uint32_t)ext_h);
		zwlr_virtual_pointer_v1_frame(app.vp);
		if (roundtrip_timeout(app.display, timeout_ms) < 0) {
			fprintf(stderr, "vptr-drag: drag step %d roundtrip failed\n", i);
			rc = 1;
			goto out;
		}
	}

	if (wait_release) {
		struct pollfd fd = { .fd = STDIN_FILENO, .events = POLLIN };

		puts("VPTR_HELD");
		fflush(stdout);
		if (poll(&fd, 1, timeout_ms) <= 0 || getchar() == EOF) {
			rc = 1;
			goto out;
		}
	}

	/* Release button and clear modifiers. */
	zwlr_virtual_pointer_v1_button(app.vp, ts++, btn_code,
			WL_POINTER_BUTTON_STATE_RELEASED);
	zwlr_virtual_pointer_v1_frame(app.vp);
	zwp_virtual_keyboard_v1_modifiers(app.vk, 0, 0, 0, 0);
	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vptr-drag: release roundtrip failed\n");
		rc = 1;
		goto out;
	}

	printf("VPTR_DRAG_OK button=%s mods=%s from=%d,%d to=%d,%d extent=%dx%d steps=%d\n",
			button_str, mods_str, x0, y0, x1, y1, ext_w, ext_h, steps);
	fflush(stdout);

out:
	if (keymap)
		xkb_keymap_unref(keymap);
	if (ctx)
		xkb_context_unref(ctx);
	cleanup_app(&app, timeout_ms);
	return rc;
}
