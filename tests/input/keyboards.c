/* Exercise the backend input path without a session, socket or real devices. */
#define main compositor_main
#include "dwl.c"
#undef main
#include <assert.h>
#include <wlr/interfaces/wlr_keyboard.h>

static void
attach(struct wlr_keyboard *kb, const char *name)
{
	static const struct wlr_keyboard_impl impl = { .name = "test" };

	wlr_keyboard_init(kb, &impl, name);
	inputdevice(NULL, &kb->base);
	assert(kb->group);
}

int
main(void)
{
	struct wlr_keyboard a = {0}, b = {0}, c = {0};
	struct xkb_keymap *map = compilelayout(NULL);
	struct device_profiles profiles = { .count = 2, .items = {
		{ .name = "*", .layout = "us", .repeat_rate = 0, .repeat_delay = 250 },
		{ .name = "external", .layout = "de", .repeat_rate = 40, .repeat_delay = 450 },
	} };
	struct config_error error;
	struct ipc_request show = { .op = IPC_CONFIG_SHOW };
	struct json reply;
	char buf[2048];
	struct wlr_keyboard_group *old;

	dpy = wl_display_create();
	event_loop = wl_display_get_event_loop(dpy);
	seat = wlr_seat_create(dpy, "test");
	wl_list_init(&profile_inputs);
	wl_list_init(&keyboard_groups);
	kb_group = createkeyboardgroup(map, repeat_rate, repeat_delay);
	xkb_keymap_unref(map);
	attach(&a, "internal");
	assert(a.group == kb_group->wlr_group);
	assert(applydevices(&profiles, &error, 0));
	attach(&b, "external");
	attach(&c, "spare");
	assert(a.group == c.group && a.group != b.group);
	json_init(&reply, buf, sizeof(buf));
	controlrequest(&show, &reply);
	assert(!reply.failed && strstr(buf, "\"name\":\"external\",\"profile\":\"external\""));
	assert(strstr(buf, "\"name\":\"spare\",\"profile\":\"*\""));
	assert(a.group->keyboard.repeat_info.rate == 0);
	assert(b.group->keyboard.repeat_info.rate == 40);
	assert(b.group->keyboard.repeat_info.delay == 450);
	/* Physical KEY_Y has XKB keycode 29. */
	assert(xkb_state_key_get_one_sym(a.xkb_state, 29) == XKB_KEY_y);
	assert(xkb_state_key_get_one_sym(b.xkb_state, 29) == XKB_KEY_z);
	old = b.group;
	strcpy(profiles.items[1].layout, "dwlmissinglayout");
	assert(!applydevices(&profiles, &error, 0));
	assert(b.group == old && a.group == c.group);
	wlr_keyboard_finish(&c);
	wlr_seat_set_keyboard(seat, &b.group->keyboard);
	wlr_keyboard_finish(&b);
	assert(wlr_seat_get_keyboard(seat) == &a.group->keyboard);
	memset(&b, 0, sizeof(b));
	attach(&b, "external");
	assert(xkb_state_key_get_one_sym(b.xkb_state, 29) == XKB_KEY_z);
	assert(seat->capabilities & WL_SEAT_CAPABILITY_KEYBOARD);
	profiles.count = 0;
	assert(applydevices(&profiles, &error, 0));
	assert(a.group == kb_group->wlr_group && b.group == a.group);
	assert(b.group->keyboard.repeat_info.rate == repeat_rate);
	assert(wl_list_length(&keyboard_groups) == 1);
	wlr_keyboard_finish(&a);
	wlr_keyboard_finish(&b);
	assert(wl_list_empty(&profile_inputs));
	assert(!(seat->capabilities & WL_SEAT_CAPABILITY_KEYBOARD));
	destroykeyboardgroup(&kb_group->destroy, NULL);
	freemaps(device_maps);
	wl_display_destroy(dpy);
	puts("PASS backend keyboard layouts, repeats, grouping, rollback and unplug");
	return 0;
}
