#ifndef DWL_TEST_ROLE_H
#define DWL_TEST_ROLE_H
#include <wayland-client.h>

/* Common test client owns registry, seat, display and shared memory buffers. */
extern struct wl_compositor *compositor;
extern struct wl_output *output;
void paint(struct wl_surface *surface, int width, int height);
void watch_focus(struct wl_surface *surface);
void fail(const char *message) __attribute__((noreturn));

/* One role implementation per executable. */
void role_global(struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
void role_start(void);
void role_finish(void);
#endif
