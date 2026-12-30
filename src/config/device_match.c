/* Pure per-device profile matching and order-independent equality (B2k). See LICENSE. */
#include "devices.h"

#include <string.h>

const struct device_profile *
device_match(const struct device_profiles *profiles, const char *name)
{
	const struct device_profile *fallback = NULL;
	int has_name = name && name[0] != '\0';
	size_t i;

	if (!profiles || profiles->count > CONFIG_DEVICES_MAX)
		return NULL;
	for (i = 0; i < profiles->count; i++) {
		const struct device_profile *p = &profiles->items[i];

		if (p->name[0] == '\0')
			continue;
		if (strcmp(p->name, "*") == 0) {
			if (!fallback)
				fallback = p;
		} else if (has_name && strcmp(p->name, name) == 0) {
			return p;
		}
	}
	return fallback;
}

static int
profile_equal(const struct device_profile *a, const struct device_profile *b)
{
	return strcmp(a->name, b->name) == 0
		&& strcmp(a->layout, b->layout) == 0
		&& a->repeat_rate == b->repeat_rate
		&& a->repeat_delay == b->repeat_delay
		&& a->tap == b->tap
		&& a->natural_scroll == b->natural_scroll
		&& a->left_handed == b->left_handed;
}

int
devices_equal(const struct device_profiles *a, const struct device_profiles *b)
{
	unsigned char matched[CONFIG_DEVICES_MAX] = {0};
	size_t i, j;

	if (!a || !b || a->count != b->count || a->count > CONFIG_DEVICES_MAX)
		return 0;
	for (i = 0; i < a->count; i++) {
		int found = 0;
		for (j = 0; j < b->count; j++) {
			if (!matched[j] && profile_equal(&a->items[i], &b->items[j])) {
				matched[j] = 1;
				found = 1;
				break;
			}
		}
		if (!found)
			return 0;
	}
	return 1;
}
