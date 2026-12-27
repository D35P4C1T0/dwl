/*
 * Wayland focus test role: xdg-shell parent + transient (modal) dialog (A1g).
 * See LICENSE file for copyright and license details.
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "xdg-shell-client-protocol.h"
#include "xdg-dialog-v1-client-protocol.h"
#include "role.h"

struct window {
	struct wl_surface *surface;
	struct xdg_surface *xdg_surface;
	struct xdg_toplevel *toplevel;
	int width;
	int height;
	int default_width;
	int default_height;
};

static struct xdg_wm_base *wm_base;
static struct xdg_wm_dialog_v1 *wm_dialog;
static struct xdg_dialog_v1 *child_dialog;
static struct window parent = { .default_width = 400, .default_height = 300 };
static struct window child = { .default_width = 240, .default_height = 160 };
static int child_created;

static void
wm_base_ping(void *data, struct xdg_wm_base *base, uint32_t serial)
{
	(void)data;
	xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener wm_base_listener = {
	.ping = wm_base_ping,
};

static void
toplevel_configure(void *data, struct xdg_toplevel *toplevel,
		int32_t width, int32_t height, struct wl_array *states)
{
	struct window *win = data;
	(void)toplevel;
	(void)states;
	win->width = width;
	win->height = height;
}

static void
toplevel_close(void *data, struct xdg_toplevel *toplevel)
{
	(void)data;
	(void)toplevel;
}

static const struct xdg_toplevel_listener toplevel_listener = {
	.configure = toplevel_configure,
	.close = toplevel_close,
};

static void
paint_window(struct window *win, uint32_t serial)
{
	int w = win->width > 0 ? win->width : win->default_width;
	int h = win->height > 0 ? win->height : win->default_height;

	xdg_surface_ack_configure(win->xdg_surface, serial);
	paint(win->surface, w, h);
}

static void
child_surface_configure(void *data, struct xdg_surface *xdg_surface,
		uint32_t serial)
{
	struct window *win = data;
	(void)xdg_surface;
	paint_window(win, serial);
}

static const struct xdg_surface_listener child_surface_listener = {
	.configure = child_surface_configure,
};

static void
create_child(void)
{
	child.surface = wl_compositor_create_surface(compositor);
	if (!child.surface)
		fail("failed to create child surface");
	child.xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, child.surface);
	if (!child.xdg_surface)
		fail("failed to create child xdg_surface");
	xdg_surface_add_listener(child.xdg_surface, &child_surface_listener, &child);
	child.toplevel = xdg_surface_get_toplevel(child.xdg_surface);
	if (!child.toplevel)
		fail("failed to create child toplevel");
	xdg_toplevel_add_listener(child.toplevel, &toplevel_listener, &child);
	xdg_toplevel_set_app_id(child.toplevel, "focus-dialog");
	xdg_toplevel_set_title(child.toplevel, "focus-dialog");
	xdg_toplevel_set_parent(child.toplevel, parent.toplevel);

	if (!getenv("TEST_NONMODAL")) {
		if (!wm_dialog)
			fail("missing xdg_wm_dialog_v1");
		child_dialog = xdg_wm_dialog_v1_get_xdg_dialog(wm_dialog, child.toplevel);
		if (!child_dialog)
			fail("failed to create xdg_dialog_v1");
		xdg_dialog_v1_set_modal(child_dialog);
	}

	watch_focus(child.surface);
	wl_surface_commit(child.surface);
}

static void
parent_surface_configure(void *data, struct xdg_surface *xdg_surface,
		uint32_t serial)
{
	struct window *win = data;
	(void)xdg_surface;
	paint_window(win, serial);
	if (!child_created) {
		child_created = 1;
		create_child();
	}
}

static const struct xdg_surface_listener parent_surface_listener = {
	.configure = parent_surface_configure,
};

static void
destroy_window(struct window *win)
{
	if (win->toplevel) {
		xdg_toplevel_destroy(win->toplevel);
		win->toplevel = NULL;
	}
	if (win->xdg_surface) {
		xdg_surface_destroy(win->xdg_surface);
		win->xdg_surface = NULL;
	}
	if (win->surface) {
		wl_surface_destroy(win->surface);
		win->surface = NULL;
	}
}

void
role_global(struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version)
{
	if (strcmp(interface, xdg_wm_base_interface.name) == 0 && !wm_base) {
		if (version < 1)
			fail("unsupported xdg_wm_base version");
		wm_base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
		if (!wm_base)
			fail("failed to bind xdg_wm_base");
		xdg_wm_base_add_listener(wm_base, &wm_base_listener, NULL);
	} else if (strcmp(interface, xdg_wm_dialog_v1_interface.name) == 0
			&& !wm_dialog && version >= 1) {
		wm_dialog = wl_registry_bind(registry, name,
				&xdg_wm_dialog_v1_interface, 1);
		if (!wm_dialog)
			fail("failed to bind xdg_wm_dialog_v1");
	}
}

void
role_start(void)
{
	if (!compositor)
		fail("missing wl_compositor");
	if (!wm_base)
		fail("missing xdg_wm_base");

	parent.surface = wl_compositor_create_surface(compositor);
	if (!parent.surface)
		fail("failed to create parent surface");
	parent.xdg_surface = xdg_wm_base_get_xdg_surface(wm_base, parent.surface);
	if (!parent.xdg_surface)
		fail("failed to create parent xdg_surface");
	xdg_surface_add_listener(parent.xdg_surface, &parent_surface_listener, &parent);
	parent.toplevel = xdg_surface_get_toplevel(parent.xdg_surface);
	if (!parent.toplevel)
		fail("failed to create parent toplevel");
	xdg_toplevel_add_listener(parent.toplevel, &toplevel_listener, &parent);
	xdg_toplevel_set_app_id(parent.toplevel, "focus-parent");
	xdg_toplevel_set_title(parent.toplevel, "focus-parent");
	wl_surface_commit(parent.surface);
}

void
role_finish(void)
{
	if (child_dialog) {
		xdg_dialog_v1_destroy(child_dialog);
		child_dialog = NULL;
	}
	destroy_window(&child);
	destroy_window(&parent);
	if (wm_dialog) {
		xdg_wm_dialog_v1_destroy(wm_dialog);
		wm_dialog = NULL;
	}
	if (wm_base) {
		xdg_wm_base_destroy(wm_base);
		wm_base = NULL;
	}
}
