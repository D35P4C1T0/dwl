#include "runtime.h"

#include <stdio.h>
#include <stdlib.h>

enum config_result
config_load(const char *path, const struct runtime_config *defaults,
		struct runtime_config *out, struct config_error *error)
{
	enum config_result result;
	struct runtime_config candidate;
	size_t len;
	char *buf;

	*error = (struct config_error){0};
	if (!(buf = malloc(CONFIG_MAX_BYTES + 1))) {
		snprintf(error->message, sizeof(error->message), "out of memory");
		return CONFIG_ERROR;
	}
	result = config_read(path, buf, &len, error);
	if (result == CONFIG_OK) {
		if (config_parse(buf, len, defaults, &candidate, error))
			*out = candidate;
		else
			result = CONFIG_ERROR;
	}
	free(buf);
	return result;
}
