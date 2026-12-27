/*
 * Minimal Wayland virtual keyboard helper for headless dwl input tests.
 *
 * Usage:
 *   vkb-send [--timeout-ms MS] --probe
 *   vkb-send [--timeout-ms MS] <combo>...
 *
 * Combos use '+'-separated modifiers and a key name, e.g. alt+2, alt+ctrl+3,
 * alt+0, alt+tab, alt+1, alt+m, alt+t.
 *
 * Exit codes:
 *   0  success
 *   1  usage, timeout, protocol, or local runtime error
 *   2  failed to connect to Wayland display
 *   3  connected, but wl_seat or zwp_virtual_keyboard_manager_v1 missing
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
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "virtual-keyboard-unstable-v1-client-protocol.h"

#define DEFAULT_TIMEOUT_MS 5000

struct sync_state {
	int done;
};

struct vkb_app {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_seat *seat;
	struct zwp_virtual_keyboard_manager_v1 *mgr;
	struct zwp_virtual_keyboard_v1 *vk;
};

struct key_entry {
	const char *name;
	uint32_t code;
};

static const struct key_entry key_table[] = {
	{ "a", KEY_A }, { "o", KEY_O }, { "e", KEY_E }, { "j", KEY_J },
	{ "z", KEY_Z }, { "v", KEY_V }, { "b", KEY_B }, { "r", KEY_R },
	{ "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "up", KEY_UP }, { "down", KEY_DOWN },
	{ "esc", KEY_ESC }, { "period", KEY_DOT }, { "comma", KEY_COMMA },
	{ "0", KEY_0 }, { "1", KEY_1 }, { "2", KEY_2 }, { "3", KEY_3 },
	{ "4", KEY_4 }, { "5", KEY_5 }, { "6", KEY_6 }, { "7", KEY_7 },
	{ "8", KEY_8 }, { "9", KEY_9 },
	{ "tab", KEY_TAB }, { "t", KEY_T }, { "u", KEY_U }, { "f", KEY_F }, { "m", KEY_M },
	{ "s", KEY_S }, { "c", KEY_C }, { "q", KEY_Q }, { "space", KEY_SPACE }, { "return", KEY_ENTER },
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
parse_pos_int(const char *s, int *out)
{
	char *end = NULL;
	long v;

	if (!s || !*s)
		return -1;
	errno = 0;
	v = strtol(s, &end, 10);
	if (errno != 0 || !end || *end != '\0' || v <= 0 || v > INT_MAX)
		return -1;
	*out = (int)v;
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
	struct vkb_app *app = data;

	(void)version;
	if (!app->seat && strcmp(iface, wl_seat_interface.name) == 0) {
		app->seat = wl_registry_bind(reg, name, &wl_seat_interface, 1);
	} else if (!app->mgr &&
			strcmp(iface, zwp_virtual_keyboard_manager_v1_interface.name) == 0) {
		app->mgr = wl_registry_bind(reg, name,
				&zwp_virtual_keyboard_manager_v1_interface, 1);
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
upload_keymap(struct zwp_virtual_keyboard_v1 *vk, struct xkb_keymap *keymap)
{
	const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
	char path[PATH_MAX];
	char *str;
	size_t size;
	int fd, n;

	if (!runtime_dir || !*runtime_dir) {
		fprintf(stderr, "vkb-send: XDG_RUNTIME_DIR is not set\n");
		return -1;
	}
	n = snprintf(path, sizeof(path), "%s/dwl-vkb-keymap-XXXXXX", runtime_dir);
	if (n < 0 || (size_t)n >= sizeof(path)) {
		fprintf(stderr, "vkb-send: XDG_RUNTIME_DIR path too long\n");
		return -1;
	}

	str = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
	if (!str) {
		fprintf(stderr, "vkb-send: xkb_keymap_get_as_string failed\n");
		return -1;
	}
	size = strlen(str) + 1;

	fd = mkstemp(path);
	if (fd < 0) {
		fprintf(stderr, "vkb-send: mkstemp failed: %s\n", strerror(errno));
		free(str);
		return -1;
	}
	unlink(path);

	if (write_all(fd, str, size) < 0) {
		fprintf(stderr, "vkb-send: write keymap failed: %s\n", strerror(errno));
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
parse_combo(struct xkb_keymap *keymap, const char *spec,
		uint32_t *mods_out, uint32_t *key_out)
{
	char buf[64];
	char *tok, *save = NULL;
	uint32_t mods = 0;
	uint32_t key = 0;
	int have_key = 0;
	size_t i;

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

		if (bit != 0) {
			mods |= bit;
			continue;
		}
		if (have_key)
			return -1;
		for (i = 0; i < sizeof(key_table) / sizeof(key_table[0]); i++) {
			if (strcmp(tok, key_table[i].name) == 0) {
				key = key_table[i].code;
				have_key = 1;
				break;
			}
		}
		if (!have_key)
			return -1;
	}
	if (!have_key)
		return -1;
	*mods_out = mods;
	*key_out = key;
	return 0;
}

static void
cleanup_app(struct vkb_app *app, int timeout_ms)
{
	if (app->vk)
		zwp_virtual_keyboard_v1_destroy(app->vk);
	if (app->mgr)
		zwp_virtual_keyboard_manager_v1_destroy(app->mgr);
	if (app->seat)
		wl_seat_destroy(app->seat);
	if (app->registry)
		wl_registry_destroy(app->registry);
	if (app->display) {
		if (wl_display_get_error(app->display) == 0)
			(void)roundtrip_timeout(app->display, timeout_ms < 1000 ? timeout_ms : 1000);
		wl_display_disconnect(app->display);
	}
}

int
main(int argc, char *argv[])
{
	static const struct xkb_rule_names rules = {
		.rules = "evdev",
		.model = "pc105",
		.layout = "us",
	};
	struct vkb_app app = {0};
	struct xkb_context *ctx = NULL;
	struct xkb_keymap *keymap = NULL;
	int timeout_ms = DEFAULT_TIMEOUT_MS;
	int probe = 0;
	int first_combo = 1;
	int i, rc = 0;
	uint32_t ts = 1;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--timeout-ms") == 0 && i + 1 < argc) {
			if (parse_pos_int(argv[++i], &timeout_ms) < 0) {
				fprintf(stderr, "vkb-send: invalid --timeout-ms\n");
				return 1;
			}
		} else if (strcmp(argv[i], "--probe") == 0) {
			probe = 1;
		} else if (argv[i][0] == '-') {
			fprintf(stderr, "vkb-send: unknown option: %s\n", argv[i]);
			return 1;
		} else {
			break;
		}
	}
	first_combo = i;

	if (!probe && first_combo >= argc) {
		fprintf(stderr, "usage: %s [--timeout-ms MS] (--probe | <combo>...)\n", argv[0]);
		return 1;
	}

	app.display = wl_display_connect(NULL);
	if (!app.display) {
		fprintf(stderr, "vkb-send: failed to connect to Wayland display\n");
		return 2;
	}
	app.registry = wl_display_get_registry(app.display);
	if (!app.registry) {
		fprintf(stderr, "vkb-send: failed to get wl_registry\n");
		rc = 1;
		goto out;
	}
	wl_registry_add_listener(app.registry, &registry_listener, &app);

	if (roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vkb-send: initial roundtrip failed: %s\n", strerror(errno));
		rc = 1;
		goto out;
	}
	if (!app.seat || !app.mgr) {
		fprintf(stderr, "vkb-send: missing globals (seat=%d virtual_keyboard_mgr=%d)\n",
				app.seat != NULL, app.mgr != NULL);
		rc = 3;
		goto out;
	}
	if (probe) {
		printf("VKB_PROBE_OK\n");
		fflush(stdout);
		goto out;
	}

	ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	if (!ctx) {
		fprintf(stderr, "vkb-send: xkb_context_new failed\n");
		rc = 1;
		goto out;
	}
	keymap = xkb_keymap_new_from_names(ctx, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
	if (!keymap) {
		fprintf(stderr, "vkb-send: xkb_keymap_new_from_names failed\n");
		rc = 1;
		goto out;
	}

	app.vk = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(app.mgr, app.seat);
	if (!app.vk) {
		fprintf(stderr, "vkb-send: create_virtual_keyboard failed\n");
		rc = 1;
		goto out;
	}
	if (upload_keymap(app.vk, keymap) < 0 ||
			roundtrip_timeout(app.display, timeout_ms) < 0) {
		fprintf(stderr, "vkb-send: keymap upload failed\n");
		rc = 1;
		goto out;
	}

	for (i = first_combo; i < argc; i++) {
		uint32_t mods = 0, key = 0;
		if (parse_combo(keymap, argv[i], &mods, &key) < 0) {
			fprintf(stderr, "vkb-send: invalid combo '%s'\n", argv[i]);
			rc = 1;
			goto out;
		}
		zwp_virtual_keyboard_v1_modifiers(app.vk, mods, 0, 0, 0);
		zwp_virtual_keyboard_v1_key(app.vk, ts++, key, WL_KEYBOARD_KEY_STATE_PRESSED);
		zwp_virtual_keyboard_v1_key(app.vk, ts++, key, WL_KEYBOARD_KEY_STATE_RELEASED);
		zwp_virtual_keyboard_v1_modifiers(app.vk, 0, 0, 0, 0);
		if (roundtrip_timeout(app.display, timeout_ms) < 0) {
			fprintf(stderr, "vkb-send: roundtrip failed after '%s'\n", argv[i]);
			rc = 1;
			goto out;
		}
	}

out:
	if (keymap)
		xkb_keymap_unref(keymap);
	if (ctx)
		xkb_context_unref(ctx);
	cleanup_app(&app, timeout_ms);
	return rc;
}
