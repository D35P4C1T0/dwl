/* Private headless focus probe. Only accepts an inherited Wayland connection. */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "role.h"

struct wl_compositor *compositor;
struct wl_output *output;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct wl_keyboard *keyboard;
static struct wl_surface *target;
static int focused, losses, presses, painted;

void
fail(const char *message)
{
	fprintf(stderr, "focus probe: %s\n", message);
	exit(1);
}

void
watch_focus(struct wl_surface *surface)
{
	target = surface;
}

void
paint(struct wl_surface *surface, int width, int height)
{
	FILE *file;
	struct wl_shm_pool *pool;
	struct wl_buffer *buffer;
	int size;

	if (width < 1 || height < 1 || width > 4096 || height > 4096)
		fail("invalid surface dimensions");
	size = width * height * 4;
	if (!(file = tmpfile()) || ftruncate(fileno(file), size))
		fail("shm allocation failed");
	pool = wl_shm_create_pool(shm, fileno(file), size);
	fclose(file);
	buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4, WL_SHM_FORMAT_XRGB8888);
	wl_shm_pool_destroy(pool);
	wl_surface_attach(surface, buffer, 0, 0);
	wl_surface_damage(surface, 0, 0, width, height);
	wl_surface_commit(surface);
	wl_buffer_destroy(buffer);
	if (surface == target)
		painted = 1;
}

static void
keymap(void *data, struct wl_keyboard *kb, uint32_t format, int fd, uint32_t size)
{
	close(fd);
}

static void
enter(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *s,
		struct wl_array *keys)
{
	focused = s == target;
}

static void
leave(void *data, struct wl_keyboard *kb, uint32_t serial, struct wl_surface *s)
{
	if (focused)
		losses++;
	focused = 0;
}

static void
key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time,
		uint32_t code, uint32_t state)
{
	if (focused && state == WL_KEYBOARD_KEY_STATE_PRESSED)
		presses++;
}

static void
modifiers(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t depressed,
		uint32_t latched, uint32_t locked, uint32_t group)
{
}

static const struct wl_keyboard_listener keys = { .keymap = keymap, .enter = enter,
	.leave = leave, .key = key, .modifiers = modifiers };

static void
global(void *data, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version)
{
	if (!strcmp(iface, "wl_compositor"))
		compositor = wl_registry_bind(r, name, &wl_compositor_interface, 1);
	else if (!strcmp(iface, "wl_output"))
		output = wl_registry_bind(r, name, &wl_output_interface, 1);
	else if (!strcmp(iface, "wl_shm"))
		shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
	else if (!strcmp(iface, "wl_seat"))
		seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
	role_global(r, name, iface, version);
}

static void
removed(void *data, struct wl_registry *r, uint32_t name)
{
}

int
main(void)
{
	static const struct wl_registry_listener registry = { global, removed };
	struct wl_display *display;
	struct wl_registry *r;
	int cmd;

	if (!getenv("WAYLAND_SOCKET") || !(display = wl_display_connect(NULL)))
		fail("missing private socket");
	r = wl_display_get_registry(display);
	wl_registry_add_listener(r, &registry, NULL);
	if (wl_display_roundtrip(display) < 0 || !seat || !shm || !compositor || !output)
		fail("missing globals");
	keyboard = wl_seat_get_keyboard(seat);
	wl_keyboard_add_listener(keyboard, &keys, NULL);
	role_start();
	while (!focused || !painted)
		if (wl_display_dispatch(display) < 0)
			fail("failed to map");
	while (1) {
		if (wl_display_roundtrip(display) < 0)
			fail("roundtrip failed");
		printf("%d %d %d\n", focused, losses, presses);
		fflush(stdout);
		cmd = getchar();
		if (cmd != '?')
			break;
	}
	role_finish();
	if (wl_display_roundtrip(display) < 0)
		fail("role shutdown failed");
	wl_keyboard_destroy(keyboard);
	wl_seat_destroy(seat);
	wl_output_destroy(output);
	wl_compositor_destroy(compositor);
	wl_shm_destroy(shm);
	wl_registry_destroy(r);
	wl_display_disconnect(display);
	return 0;
}
