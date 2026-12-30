#ifndef DWL_CONFIG_RUNTIME_H
#define DWL_CONFIG_RUNTIME_H

#include <stddef.h>
#include "bindings.h"
#include "rules.h"
#include "devices.h"

#define CONFIG_MAX_BYTES (256 * 1024)
#define CONFIG_PATH_MAX 4096
#define CONFIG_GAP_MAX 256

struct gap_config {
	int inner, outer, smart;
};

struct runtime_config {
	struct gap_config gaps;
	struct config_bindings bindings;
	struct config_rules rules;
	struct device_profiles devices;
};

struct config_error {
	char path[CONFIG_PATH_MAX];
	int line;
	char message[256];
};

enum config_result { CONFIG_ERROR, CONFIG_OK, CONFIG_MISSING };

/* Resolve the same path for the initial watch snapshot and the reader. */
int config_resolve_path(const char *path, char out[CONFIG_PATH_MAX], const char **err_msg);

/* NULL path selects XDG lookup. Always fill error->path when resolved.
 * Success writes a NUL-terminated buffer (CONFIG_MAX_BYTES + 1) and length. */
enum config_result config_read(const char *path, char *buf, size_t *len,
		struct config_error *error);

/* On error preserve out, retain error->path and set line (0 if unknown)
 * and message. Input is NUL-terminated with len excluding the terminator. */
int config_parse(const char *buf, size_t len, const struct runtime_config *defaults,
		struct runtime_config *out, struct config_error *error);

/* Compose read and parse. Only CONFIG_OK modifies out. */
enum config_result config_load(const char *path, const struct runtime_config *defaults,
		struct runtime_config *out, struct config_error *error);

void config_format_text(const char *text, int len, char *dst, size_t cap);

#endif
