/* Included by dwl.c. Backend devices own their registration lifetime.
 * Virtual protocol devices retain their client-supplied keymaps. */
#include "input_pointers.h"

typedef struct {
	struct wl_list link;
	struct wl_listener destroy;
	struct wlr_input_device *device;
} ProfileInput;

static struct wl_list profile_inputs, keyboard_groups;
static struct device_profiles device_profiles;
static struct xkb_keymap *device_maps[CONFIG_DEVICES_MAX];

static struct xkb_keymap *
compilelayout(const char *layout)
{
	struct xkb_rule_names names = xkb_rules;
	struct xkb_context *context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	struct xkb_keymap *map;

	if (!context)
		return NULL;
	if (layout && *layout) {
		names.layout = layout;
		names.variant = "";
	}
	map = xkb_keymap_new_from_names(context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
	xkb_context_unref(context);
	return map;
}

static void
freemaps(struct xkb_keymap **maps)
{
	size_t i;

	for (i = 0; i < CONFIG_DEVICES_MAX; i++)
		xkb_keymap_unref(maps[i]);
}

static void
inputcaps(int virtual_fallback)
{
	KeyboardGroup *g;
	uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
	struct wlr_keyboard *active = wlr_seat_get_keyboard(seat);
	struct wlr_keyboard_group *current = active ? wlr_keyboard_group_from_wlr_keyboard(active) : NULL;

	wl_list_for_each(g, &keyboard_groups, link) {
		if (wl_list_empty(&g->wlr_group->devices))
			continue;
		if (!current || wl_list_empty(&current->devices))
			wlr_seat_set_keyboard(seat, &g->wlr_group->keyboard);
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
		break;
	}
	/* Keep the advertised keyboard between short-lived virtual key senders. */
	if (virtual_fallback && !(caps & WL_SEAT_CAPABILITY_KEYBOARD)) {
		wlr_seat_set_keyboard(seat, &kb_group->wlr_group->keyboard);
		caps |= WL_SEAT_CAPABILITY_KEYBOARD;
	}
	wlr_seat_set_capabilities(seat, caps);
}

static void
prunegroups(void)
{
	KeyboardGroup *g, *tmp;

	wl_list_for_each_safe(g, tmp, &keyboard_groups, link)
		if (g != kb_group && !g->virtual_keyboard && wl_list_empty(&g->wlr_group->devices))
			destroykeyboardgroup(&g->destroy, NULL);
}

static void
forgetinput(struct wl_listener *listener, void *data)
{
	ProfileInput *input = wl_container_of(listener, input, destroy);

	if (input->device->type == WLR_INPUT_DEVICE_KEYBOARD) {
		struct wlr_keyboard *kb = wlr_keyboard_from_input_device(input->device);
		if (kb->group) {
			KeyboardGroup *g = kb->group->data;
			wl_event_source_timer_update(g->key_repeat_source, 0);
			wlr_keyboard_group_remove_keyboard(kb->group, kb);
		}
		prunegroups();
		inputcaps(0);
	}
	wl_list_remove(&input->destroy.link);
	wl_list_remove(&input->link);
	free(input);
}

static void
trackinput(struct wlr_input_device *device)
{
	ProfileInput *input = ecalloc(1, sizeof(*input));

	input->device = device;
	wl_list_insert(&profile_inputs, &input->link);
	LISTEN(&device->events.destroy, &input->destroy, forgetinput);
}

/* Keep modifiers shared between keyboards with the same effective settings. */
static KeyboardGroup *
keyboardprofile(const struct device_profile *p)
{
	KeyboardGroup *g;
	const char *layout = p ? p->layout : "";
	int rate = p && p->repeat_rate >= 0 ? p->repeat_rate : repeat_rate;
	int delay = p && p->repeat_delay >= 0 ? p->repeat_delay : repeat_delay;
	struct xkb_keymap *map = *layout ? device_maps[p - device_profiles.items]
			: kb_group->wlr_group->keyboard.keymap;

	wl_list_for_each(g, &keyboard_groups, link) {
		struct wlr_keyboard *kb = &g->wlr_group->keyboard;
		if (!g->virtual_keyboard && !strcmp(g->layout_name, layout)
				&& kb->repeat_info.rate == rate && kb->repeat_info.delay == delay)
			return g;
	}
	g = createkeyboardgroup(map, rate, delay);
	snprintf(g->layout_name, sizeof(g->layout_name), "%s", layout);
	return g;
}

static void
profilekeyboard(struct wlr_keyboard *kb)
{
	KeyboardGroup *g = keyboardprofile(device_match(&device_profiles, kb->base.name));
	struct wlr_keyboard *target = &g->wlr_group->keyboard;
	int selected = !kb->group || wlr_seat_get_keyboard(seat) == &kb->group->keyboard;

	if (kb->group == g->wlr_group)
		return;
	if (kb->group) {
		KeyboardGroup *old = kb->group->data;
		wl_event_source_timer_update(old->key_repeat_source, 0);
		wlr_keyboard_group_remove_keyboard(kb->group, kb);
	}
	if (!wlr_keyboard_set_keymap(kb, target->keymap)
			|| !wlr_keyboard_group_add_keyboard(g->wlr_group, kb))
		die("failed to attach keyboard to profile");
	if (selected)
		wlr_seat_set_keyboard(seat, target);
}

/* Validate all layouts, including those for devices not yet attached. */
static int
applydevices(const struct device_profiles *next, struct config_error *error, int startup)
{
	struct xkb_keymap *maps[CONFIG_DEVICES_MAX] = {0};
	ProfileInput *input;
	size_t i;

	for (i = 0; i < next->count; i++) {
		const struct device_profile *p = &next->items[i];
		if (*p->layout && !(maps[i] = compilelayout(p->layout))) {
			error->line = p->line;
			snprintf(error->message, sizeof(error->message),
					"devices[%zu].layout cannot compile XKB layout '%s'", i + 1, p->layout);
			freemaps(maps);
			return 0;
		}
	}
	freemaps(device_maps);
	memcpy(device_maps, maps, sizeof(maps));
	device_profiles = *next;
	if (startup)
		return 1;
	wl_list_for_each(input, &profile_inputs, link) {
		struct wlr_input_device *d = input->device;
		if (d->type == WLR_INPUT_DEVICE_KEYBOARD)
			profilekeyboard(wlr_keyboard_from_input_device(d));
		else
			profilepointer(wlr_libinput_get_device_handle(d), device_match(next, d->name));
	}
	prunegroups();
	return 1;
}
