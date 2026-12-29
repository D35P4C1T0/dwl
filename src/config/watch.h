#ifndef DWL_CONFIG_WATCH_H
#define DWL_CONFIG_WATCH_H

#include <sys/stat.h>

struct config_watch {
	struct stat last;
	int present, pending;
};

/* Start before the initial load. Observe the target of symlinks. */
void config_watch_init(struct config_watch *watch, const char *path);

/* Sample every 250 ms when input policy permits. Return 1 once after
 * a changed regular file has been stable for two consecutive samples. */
int config_watch_poll(struct config_watch *watch, const char *path);

#endif
