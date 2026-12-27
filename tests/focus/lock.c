/*
 * ext-session-lock-v1 single-output focus test role (C1g).
 * See LICENSE file for copyright and license details.
 */
#include "ext-session-lock-v1-client-protocol.h"
#include "role.h"

#include <limits.h>
#include <string.h>

static struct ext_session_lock_manager_v1 *lock_mgr;
static struct ext_session_lock_v1 *session_lock;
static struct ext_session_lock_surface_v1 *lock_surface;
static struct wl_surface *surface;
static int got_locked;

static void
lock_locked(void *data, struct ext_session_lock_v1 *lock)
{
	(void)data;
	(void)lock;
	got_locked = 1;
}

static void
lock_finished(void *data, struct ext_session_lock_v1 *lock)
{
	(void)data;
	(void)lock;
	if (!got_locked)
		fail("session lock finished before locked");
}

static const struct ext_session_lock_v1_listener lock_listener = {
	.locked = lock_locked,
	.finished = lock_finished,
};

static void
lock_surface_configure(void *data, struct ext_session_lock_surface_v1 *ls,
		uint32_t serial, uint32_t width, uint32_t height)
{
	(void)data;
	if (width == 0 || height == 0 || width > INT_MAX || height > INT_MAX)
		fail("invalid lock surface configure dimensions");
	ext_session_lock_surface_v1_ack_configure(ls, serial);
	paint(surface, (int)width, (int)height);
}

static const struct ext_session_lock_surface_v1_listener lock_surface_listener = {
	.configure = lock_surface_configure,
};

void
role_global(struct wl_registry *registry, uint32_t name,
		const char *interface, uint32_t version)
{
	(void)version;
	if (!lock_mgr &&
			strcmp(interface, ext_session_lock_manager_v1_interface.name) == 0) {
		lock_mgr = wl_registry_bind(registry, name,
				&ext_session_lock_manager_v1_interface, 1);
	}
}

void
role_start(void)
{
	if (!compositor)
		fail("missing wl_compositor");
	if (!output)
		fail("missing wl_output");
	if (!lock_mgr)
		fail("missing ext_session_lock_manager_v1");

	session_lock = ext_session_lock_manager_v1_lock(lock_mgr);
	if (!session_lock)
		fail("ext_session_lock_manager_v1_lock failed");
	ext_session_lock_v1_add_listener(session_lock, &lock_listener, NULL);

	surface = wl_compositor_create_surface(compositor);
	if (!surface)
		fail("wl_compositor_create_surface failed");
	watch_focus(surface);

	lock_surface = ext_session_lock_v1_get_lock_surface(
			session_lock, surface, output);
	if (!lock_surface)
		fail("ext_session_lock_v1_get_lock_surface failed");
	ext_session_lock_surface_v1_add_listener(
			lock_surface, &lock_surface_listener, NULL);
}

void
role_finish(void)
{
	int was_locked = got_locked;

	if (session_lock) {
		if (was_locked)
			ext_session_lock_v1_unlock_and_destroy(session_lock);
		else
			ext_session_lock_v1_destroy(session_lock);
		session_lock = NULL;
	}
	if (lock_surface) {
		ext_session_lock_surface_v1_destroy(lock_surface);
		lock_surface = NULL;
	}
	if (surface) {
		wl_surface_destroy(surface);
		surface = NULL;
	}
	if (lock_mgr) {
		ext_session_lock_manager_v1_destroy(lock_mgr);
		lock_mgr = NULL;
	}
	if (!was_locked)
		fail("session lock did not receive locked event");
}
