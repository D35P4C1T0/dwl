#ifndef DWL_CONFIG_DEVICES_H
#define DWL_CONFIG_DEVICES_H

#include <stddef.h>

#define CONFIG_DEVICES_MAX 16
#define DEVICE_NAME_MAX 128
#define DEVICE_LAYOUT_MAX 64

struct device_profile {
	char name[DEVICE_NAME_MAX], layout[DEVICE_LAYOUT_MAX];
	int repeat_rate, repeat_delay; /* -1 omitted */
	int tap, natural_scroll, left_handed; /* -1 omitted */
	int line;
};

struct device_profiles {
	size_t count;
	struct device_profile items[CONFIG_DEVICES_MAX];
};

struct config_error;
struct toml_datum_t;
int config_devices_parse(const struct toml_datum_t *array, struct device_profiles *out,
		struct config_error *error);
/* One whole profile per device. Prefer exact names over "*". */
const struct device_profile *device_match(const struct device_profiles *profiles,
		const char *name);
int devices_equal(const struct device_profiles *a, const struct device_profiles *b);

#endif
