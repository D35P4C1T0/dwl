#ifndef DWL_CONFIG_BINDINGS_H
#define DWL_CONFIG_BINDINGS_H

#include <stddef.h>

#define CONFIG_BINDINGS_MAX 64

enum binding_modifier {
	BIND_ALT = 1, BIND_CTRL = 2, BIND_SHIFT = 4, BIND_SUPER = 8
};

enum binding_action {
	BIND_PREVIOUS, BIND_TOGGLEGAPS,
	BIND_FOCUS_LEFT, BIND_FOCUS_RIGHT, BIND_FOCUS_UP, BIND_FOCUS_DOWN,
	BIND_SWAP_LEFT, BIND_SWAP_RIGHT, BIND_SWAP_UP, BIND_SWAP_DOWN
};

struct binding_chord {
	unsigned mods;
	char key[8]; /* canonical XKB name, including terminator */
};

struct config_binding {
	struct binding_chord chord;
	enum binding_action action;
};

struct config_bindings {
	size_t count;
	struct config_binding items[CONFIG_BINDINGS_MAX];
};

struct config_error;
struct toml_datum_t;

const char *config_action_name(enum binding_action action);

/* Length-delimited input. Return 1 on success, 0 with unchanged out on error. */
int config_chord(const char *text, size_t len, struct binding_chord *out);
int config_bindings_parse(const struct toml_datum_t *table,
		struct config_bindings *out, struct config_error *error);

#endif
