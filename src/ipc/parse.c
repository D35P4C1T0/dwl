/*
 * Strict length-delimited parser for dwl v1 IPC requests (A2a).
 * See LICENSE file for copyright and license details.
 */
#include "protocol.h"

#include <string.h>

static int
tok_eq(const char *s, size_t len, const char *lit)
{
	size_t n = strlen(lit);
	return len == n && memcmp(s, lit, n) == 0;
}

/*
 * Extract the next space-delimited token starting at *pos.
 * Returns 1 on a non-empty token, setting *more to 1 if a single space
 * separator followed (in which case *pos points just past it), or 0 at end.
 */
static int
next_token(const char *data, size_t len, size_t *pos,
		const char **tok, size_t *tok_len, int *more)
{
	size_t start = *pos;
	size_t i = start;

	if (start >= len || data[start] == ' ')
		return 0;

	while (i < len && data[i] != ' ')
		i++;

	*tok = data + start;
	*tok_len = i - start;
	if (i < len) {
		*more = 1;
		*pos = i + 1;
	} else {
		*more = 0;
		*pos = len;
	}
	return 1;
}

static int
parse_positive_u64(const char *s, size_t len, uint64_t *out)
{
	uint64_t val = 0;
	size_t i;

	if (len == 0 || s[0] < '1' || s[0] > '9')
		return 0;

	for (i = 0; i < len; i++) {
		uint64_t digit;
		if (s[i] < '0' || s[i] > '9')
			return 0;
		digit = (uint64_t)(s[i] - '0');
		if (val > (UINT64_MAX - digit) / 10u)
			return 0;
		val = val * 10u + digit;
	}

	*out = val;
	return 1;
}

static int
parse_positive_u32(const char *s, size_t len, uint32_t *out)
{
	uint64_t val = 0;

	if (!parse_positive_u64(s, len, &val) || val > UINT32_MAX)
		return 0;
	*out = (uint32_t)val;
	return 1;
}

static int
parse_direction(const char *s, size_t len, DwlDirection *out)
{
	if (tok_eq(s, len, "left")) {
		*out = DWL_DIR_LEFT;
		return 1;
	}
	if (tok_eq(s, len, "right")) {
		*out = DWL_DIR_RIGHT;
		return 1;
	}
	if (tok_eq(s, len, "up")) {
		*out = DWL_DIR_UP;
		return 1;
	}
	if (tok_eq(s, len, "down")) {
		*out = DWL_DIR_DOWN;
		return 1;
	}
	return 0;
}

static int
parse_setting(const char *s, size_t len, SettingKind *kind)
{
	static const char *const names[] = {
		[SettingLayout] = "layout", [SettingGaps] = "gaps",
		[SettingFloating] = "floating", [SettingFullscreen] = "fullscreen",
		[SettingResize] = "resize",
	};
	size_t i;

	for (i = 0; i < sizeof(names) / sizeof(*names); i++) {
		if (tok_eq(s, len, names[i])) {
			*kind = (SettingKind)i;
			return 1;
		}
	}
	return 0;
}

static int
parse_value(const char *s, size_t len, SettingKind kind, SettingValue *value)
{
	struct option { const char *name; SettingValue value; };
	static const struct option layouts[] = {
		{ "tile", ValueTile }, { "monocle", ValueMonocle },
		{ "floating", ValueFloating }, { "centered", ValueCentered },
		{ "previous", ValuePrevious }, { NULL, 0 }
	}, toggles[] = {
		{ "on", ValueOn }, { "off", ValueOff }, { "toggle", ValueToggle }, { NULL, 0 }
	};
	const struct option *entry;
	static const SettingValue directions[] = {
		[DWL_DIR_LEFT] = ValueLeft, [DWL_DIR_RIGHT] = ValueRight,
		[DWL_DIR_UP] = ValueUp, [DWL_DIR_DOWN] = ValueDown,
	};
	DwlDirection dir;

	if (kind == SettingResize) {
		if (!parse_direction(s, len, &dir))
			return 0;
		*value = directions[dir];
		return 1;
	}
	for (entry = kind == SettingLayout ? layouts : toggles; entry->name; entry++) {
		if (tok_eq(s, len, entry->name)) {
			*value = entry->value;
			return 1;
		}
	}
	return 0;
}

static int
parse_setting_triple(const char *data, size_t len, size_t *pos,
		const char *tok, size_t tok_len, int *more, SettingAction *action)
{
	if (!parse_setting(tok, tok_len, &action->kind))
		return 0;
	if (!*more || !next_token(data, len, pos, &tok, &tok_len, more)
			|| !*more || !parse_positive_u64(tok, tok_len, &action->id))
		return 0;
	if (!next_token(data, len, pos, &tok, &tok_len, more)
			|| !parse_value(tok, tok_len, action->kind, &action->value))
		return 0;
	return 1;
}

int
ipc_parse(const char *data, size_t len, struct ipc_request *out)
{
	struct ipc_request req = {0};
	SettingAction step;
	size_t pos = 0;
	const char *tok = NULL;
	size_t tok_len = 0;
	int more = 0;

	if (!data || !out || len == 0 || len > IPC_REQUEST_MAX)
		return 0;

	if (!next_token(data, len, &pos, &tok, &tok_len, &more)
			|| !tok_eq(tok, tok_len, IPC_VERSION) || !more)
		return 0;

	if (!next_token(data, len, &pos, &tok, &tok_len, &more))
		return 0;

	if (tok_eq(tok, tok_len, "clients")) {
		req.op = IPC_CLIENTS;
	} else if (tok_eq(tok, tok_len, "outputs")) {
		req.op = IPC_OUTPUTS;
	} else if (tok_eq(tok, tok_len, "tags")) {
		req.op = IPC_TAGS;
	} else if (tok_eq(tok, tok_len, "bindings")) {
		req.op = IPC_BINDINGS;
	} else if (tok_eq(tok, tok_len, "capabilities")) {
		req.op = IPC_CAPABILITIES;
	} else if (tok_eq(tok, tok_len, "config")) {
		if (!more || !next_token(data, len, &pos, &tok, &tok_len, &more)
				|| !tok_eq(tok, tok_len, "show"))
			return 0;
		req.op = IPC_CONFIG_SHOW;
	} else if (tok_eq(tok, tok_len, "reload")) {
		req.op = IPC_RELOAD;
	} else if (tok_eq(tok, tok_len, "subscribe")) {
		req.op = IPC_SUBSCRIBE;
	} else if (tok_eq(tok, tok_len, "view")
			|| tok_eq(tok, tok_len, "toggleview")) {
		req.op = tok[0] == 'v' ? IPC_VIEW : IPC_TOGGLEVIEW;
		if (!more)
			return 0;
		if (!next_token(data, len, &pos, &tok, &tok_len, &more)
				|| !more || !parse_positive_u64(tok, tok_len, &req.id))
			return 0;
		if (!next_token(data, len, &pos, &tok, &tok_len, &more)
				|| more || !parse_positive_u32(tok, tok_len, &req.mask))
			return 0;
		*out = req;
		return 1;
	} else if (tok_eq(tok, tok_len, "previous")
			|| tok_eq(tok, tok_len, "inspect")) {
		req.op = tok[0] == 'p' ? IPC_PREVIOUS : IPC_INSPECT;
		if (!more)
			return 0;
		if (!next_token(data, len, &pos, &tok, &tok_len, &more)
				|| more || !parse_positive_u64(tok, tok_len, &req.id))
			return 0;
		*out = req;
		return 1;
	} else if (tok_eq(tok, tok_len, "focus") || tok_eq(tok, tok_len, "swap")) {
		req.op = tok[0] == 'f' ? IPC_FOCUS : IPC_SWAP;
		if (!more)
			return 0;
		if (!next_token(data, len, &pos, &tok, &tok_len, &more)
				|| !more || !parse_positive_u64(tok, tok_len, &req.id))
			return 0;
		if (!next_token(data, len, &pos, &tok, &tok_len, &more)
				|| more || !parse_direction(tok, tok_len, &req.direction))
			return 0;
		*out = req;
		return 1;
	} else if (tok_eq(tok, tok_len, "batch")) {
		req.op = IPC_BATCH;
		if (!more)
			return 0;
		while (more) {
			if (req.count >= IPC_BATCH_MAX)
				return 0;
			if (!next_token(data, len, &pos, &tok, &tok_len, &more)
					|| !parse_setting_triple(data, len, &pos, tok, tok_len,
						&more, &req.batch[req.count]))
				return 0;
			req.count++;
		}
		*out = req;
		return 1;
	} else if (parse_setting_triple(data, len, &pos, tok, tok_len, &more, &step)) {
		if (more)
			return 0;
		req.op = IPC_SETTING;
		req.kind = step.kind;
		req.id = step.id;
		req.value = step.value;
		*out = req;
		return 1;
	} else {
		return 0;
	}

	if (more)
		return 0;

	*out = req;
	return 1;
}
