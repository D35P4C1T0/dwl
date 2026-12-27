/*
 * wlr-layer-shell-unstable-v1 exclusive-keyboard overlay role for focus
 * precedence tests (Task B1g).
 */
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "role.h"

#include <limits.h>
#include <string.h>

#define LAYER_WIDTH  200
#define LAYER_HEIGHT 100

static struct zwlr_layer_shell_v1 *layer_shell;
static uint32_t layer_shell_version;
static struct wl_surface *surface;
static struct zwlr_layer_surface_v1 *layer_surface;

static void
handle_configure(void *data, struct zwlr_layer_surface_v1 *ls,
		uint32_t serial, uint32_t width, uint32_t height)
{
	int w = width > 0 && width <= INT_MAX ? (int)width : LAYER_WIDTH;
	int h = height > 0 && height <= INT_MAX ? (int)height : LAYER_HEIGHT;

	(void)data;
	zwlr_layer_surface_v1_ack_configure(ls, serial);
	if (surface)
		paint(surface, w, h);
}

static void
handle_closed(void *data, struct zwlr_layer_surface_v1 *ls)
{
	(void)data;
	if (ls == layer_surface) {
		zwlr_layer_surface_v1_destroy(layer_surface);
		layer_surface = NULL;
	}
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
	.configure = handle_configure,
	.closed = handle_closed,
};

void
role_global(struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version)
{
	if (!layer_shell && strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		layer_shell_version = version < 4 ? version : 4;
		layer_shell = wl_registry_bind(registry, name,
				&zwlr_layer_shell_v1_interface, layer_shell_version);
		if (!layer_shell)
			fail("failed to bind zwlr_layer_shell_v1");
	}
}

void
role_start(void)
{
	if (!compositor)
		fail("missing wl_compositor");
	if (!layer_shell)
		fail("missing zwlr_layer_shell_v1");

	surface = wl_compositor_create_surface(compositor);
	if (!surface)
		fail("wl_compositor_create_surface failed");

	watch_focus(surface);

	layer_surface = zwlr_layer_shell_v1_get_layer_surface(layer_shell,
			surface, output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "focus-layer");
	if (!layer_surface)
		fail("zwlr_layer_shell_v1_get_layer_surface failed");

	zwlr_layer_surface_v1_set_size(layer_surface, LAYER_WIDTH, LAYER_HEIGHT);
	zwlr_layer_surface_v1_set_exclusive_zone(layer_surface, 0);
	zwlr_layer_surface_v1_set_keyboard_interactivity(layer_surface,
			ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE);
	zwlr_layer_surface_v1_add_listener(layer_surface, &layer_surface_listener, NULL);
	wl_surface_commit(surface);
}

void
role_finish(void)
{
	if (layer_surface) {
		zwlr_layer_surface_v1_destroy(layer_surface);
		layer_surface = NULL;
	}
	if (surface) {
		wl_surface_destroy(surface);
		surface = NULL;
	}
	if (layer_shell) {
		if (layer_shell_version >= 3)
			zwlr_layer_shell_v1_destroy(layer_shell);
		else
			wl_proxy_destroy((struct wl_proxy *)layer_shell);
		layer_shell = NULL;
	}
}
