/*
 * Standalone strict C tests for src/ipc/parse.c (A2a).
 * See LICENSE file for copyright and license details.
 */
#include "protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...) do { \
	g_checks++; \
	if (!(cond)) { \
		g_failures++; \
		fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
		fprintf(stderr, __VA_ARGS__); \
		fprintf(stderr, "\n"); \
	} \
} while (0)

/* Copy exact len bytes into an un-terminated heap buffer so ASan catches any over-read. */
static int
parse_exact(const char *bytes, size_t len, struct ipc_request *out)
{
	char *buf;
	int rc;

	if (len == 0)
		return ipc_parse("", 0, out);

	buf = malloc(len);
	if (!buf) {
		fprintf(stderr, "FAIL: malloc(%zu)\n", len);
		exit(EXIT_FAILURE);
	}
	memcpy(buf, bytes, len);
	rc = ipc_parse(buf, len, out);
	free(buf);
	return rc;
}

static void
check_reject(const char *name, const char *bytes, size_t len)
{
	const struct ipc_request sentinel = {
		.op = IPC_CAPABILITIES,
		.id = 0xDEADBEEF12345678ULL,
		.direction = DWL_DIR_DOWN,
		.mask = 0xCAFEBABEu,
		.kind = SettingResize,
		.value = ValueDown,
	};
	struct ipc_request out = sentinel;
	int rc = parse_exact(bytes, len, &out);

	CHECK(rc == 0, "%s: expected failure, got %d", name, rc);
	CHECK(out.op == sentinel.op && out.id == sentinel.id
			&& out.direction == sentinel.direction
			&& out.mask == sentinel.mask
			&& out.kind == sentinel.kind
			&& out.value == sentinel.value,
			"%s: out mutated on failure", name);
}

static void
test_valid_cases(void)
{
	const struct {
		const char *input;
		enum ipc_op op;
		uint64_t id;
		DwlDirection dir;
		uint32_t mask;
		SettingKind kind;
		SettingValue value;
	} cases[] = {
		{ "v1 clients", IPC_CLIENTS, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 outputs", IPC_OUTPUTS, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 tags", IPC_TAGS, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 bindings", IPC_BINDINGS, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 capabilities", IPC_CAPABILITIES, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 config show", IPC_CONFIG_SHOW, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 reload", IPC_RELOAD, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 subscribe", IPC_SUBSCRIBE, 0, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 focus 1 left", IPC_FOCUS, 1, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 focus 42 right", IPC_FOCUS, 42, DWL_DIR_RIGHT, 0, SettingLayout, ValueOff },
		{ "v1 swap 999 up", IPC_SWAP, 999, DWL_DIR_UP, 0, SettingLayout, ValueOff },
		{ "v1 swap 18446744073709551615 down", IPC_SWAP, UINT64_MAX, DWL_DIR_DOWN, 0, SettingLayout, ValueOff },
		{ "v1 focus 10000000000000000000 left", IPC_FOCUS, 10000000000000000000ULL, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 view 1 1", IPC_VIEW, 1, DWL_DIR_LEFT, 1, SettingLayout, ValueOff },
		{ "v1 view 42 511", IPC_VIEW, 42, DWL_DIR_LEFT, 511, SettingLayout, ValueOff },
		{ "v1 view 18446744073709551615 4294967295", IPC_VIEW, UINT64_MAX, DWL_DIR_LEFT, UINT32_MAX, SettingLayout, ValueOff },
		{ "v1 toggleview 1 1", IPC_TOGGLEVIEW, 1, DWL_DIR_LEFT, 1, SettingLayout, ValueOff },
		{ "v1 toggleview 42 511", IPC_TOGGLEVIEW, 42, DWL_DIR_LEFT, 511, SettingLayout, ValueOff },
		{ "v1 toggleview 18446744073709551615 4294967295", IPC_TOGGLEVIEW, UINT64_MAX, DWL_DIR_LEFT, UINT32_MAX, SettingLayout, ValueOff },
		{ "v1 previous 1", IPC_PREVIOUS, 1, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 previous 42", IPC_PREVIOUS, 42, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 previous 18446744073709551615", IPC_PREVIOUS, UINT64_MAX, DWL_DIR_LEFT, 0, SettingLayout, ValueOff },
		{ "v1 layout 1 tile", IPC_SETTING, 1, DWL_DIR_LEFT, 0, SettingLayout, ValueTile },
		{ "v1 layout 2 monocle", IPC_SETTING, 2, DWL_DIR_LEFT, 0, SettingLayout, ValueMonocle },
		{ "v1 layout 3 floating", IPC_SETTING, 3, DWL_DIR_LEFT, 0, SettingLayout, ValueFloating },
		{ "v1 layout 4 centered", IPC_SETTING, 4, DWL_DIR_LEFT, 0, SettingLayout, ValueCentered },
		{ "v1 layout 18446744073709551615 previous", IPC_SETTING, UINT64_MAX, DWL_DIR_LEFT, 0, SettingLayout, ValuePrevious },
		{ "v1 gaps 1 on", IPC_SETTING, 1, DWL_DIR_LEFT, 0, SettingGaps, ValueOn },
		{ "v1 gaps 2 off", IPC_SETTING, 2, DWL_DIR_LEFT, 0, SettingGaps, ValueOff },
		{ "v1 gaps 18446744073709551615 toggle", IPC_SETTING, UINT64_MAX, DWL_DIR_LEFT, 0, SettingGaps, ValueToggle },
		{ "v1 floating 1 on", IPC_SETTING, 1, DWL_DIR_LEFT, 0, SettingFloating, ValueOn },
		{ "v1 floating 42 off", IPC_SETTING, 42, DWL_DIR_LEFT, 0, SettingFloating, ValueOff },
		{ "v1 floating 18446744073709551615 toggle", IPC_SETTING, UINT64_MAX, DWL_DIR_LEFT, 0, SettingFloating, ValueToggle },
		{ "v1 fullscreen 1 on", IPC_SETTING, 1, DWL_DIR_LEFT, 0, SettingFullscreen, ValueOn },
		{ "v1 fullscreen 42 off", IPC_SETTING, 42, DWL_DIR_LEFT, 0, SettingFullscreen, ValueOff },
		{ "v1 fullscreen 18446744073709551615 toggle", IPC_SETTING, UINT64_MAX, DWL_DIR_LEFT, 0, SettingFullscreen, ValueToggle },
		{ "v1 resize 1 left", IPC_SETTING, 1, DWL_DIR_LEFT, 0, SettingResize, ValueLeft },
		{ "v1 resize 2 right", IPC_SETTING, 2, DWL_DIR_LEFT, 0, SettingResize, ValueRight },
		{ "v1 resize 3 up", IPC_SETTING, 3, DWL_DIR_LEFT, 0, SettingResize, ValueUp },
		{ "v1 resize 18446744073709551615 down", IPC_SETTING, UINT64_MAX, DWL_DIR_LEFT, 0, SettingResize, ValueDown },
	};
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct ipc_request out = { IPC_SWAP, 77, DWL_DIR_UP, 0x12345678u, SettingResize, ValueDown };
		size_t len = strlen(cases[i].input);
		int rc = parse_exact(cases[i].input, len, &out);

		CHECK(rc == 1, "valid[%s]: expected 1, got %d", cases[i].input, rc);
		CHECK(out.op == cases[i].op && out.id == cases[i].id
				&& out.direction == cases[i].dir
				&& out.mask == cases[i].mask
				&& out.kind == cases[i].kind
				&& out.value == cases[i].value,
				"valid[%s]: got (op=%d id=%llu dir=%d mask=%u kind=%d val=%d)",
				cases[i].input, (int)out.op,
				(unsigned long long)out.id, (int)out.direction, out.mask,
				(int)out.kind, (int)out.value);
	}

	/* Non-terminated slices inside larger buffers with trailing garbage */
	{
		const char raw[] = "v1 swap 42 rightEXTRA_GARBAGE";
		struct ipc_request out = {0};
		int rc = ipc_parse(raw, 16, &out);
		CHECK(rc == 1 && out.op == IPC_SWAP && out.id == 42
				&& out.direction == DWL_DIR_RIGHT && out.mask == 0,
				"non-terminated swap slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 view 7 255EXTRA";
		struct ipc_request out = {0};
		int rc = ipc_parse(raw, 13, &out);
		CHECK(rc == 1 && out.op == IPC_VIEW && out.id == 7
				&& out.direction == DWL_DIR_LEFT && out.mask == 255,
				"non-terminated view slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 subscribeEXTRA";
		struct ipc_request out = {0};
		int rc = ipc_parse(raw, 12, &out);
		CHECK(rc == 1 && out.op == IPC_SUBSCRIBE && out.id == 0
				&& out.direction == DWL_DIR_LEFT && out.mask == 0,
				"non-terminated subscribe slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 toggleview 7 255EXTRA";
		struct ipc_request out = {0};
		int rc = ipc_parse(raw, 19, &out);
		CHECK(rc == 1 && out.op == IPC_TOGGLEVIEW && out.id == 7
				&& out.direction == DWL_DIR_LEFT && out.mask == 255,
				"non-terminated toggleview slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 previous 7EXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingResize, ValueDown };
		int rc = ipc_parse(raw, 13, &out);
		CHECK(rc == 1 && out.op == IPC_PREVIOUS && out.id == 7
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingLayout && out.value == ValueOff,
				"non-terminated previous slice parsed strictly by len with zero mask");
	}
	{
		const char raw[] = "v1 layout 9 centeredEXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingResize, ValueDown };
		int rc = ipc_parse(raw, 20, &out);
		CHECK(rc == 1 && out.op == IPC_SETTING && out.id == 9
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingLayout && out.value == ValueCentered,
				"non-terminated layout slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 gaps 9 toggleEXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingResize, ValueDown };
		int rc = ipc_parse(raw, 16, &out);
		CHECK(rc == 1 && out.op == IPC_SETTING && out.id == 9
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingGaps && out.value == ValueToggle,
				"non-terminated gaps slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 floating 9 onEXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingResize, ValueDown };
		int rc = ipc_parse(raw, 16, &out);
		CHECK(rc == 1 && out.op == IPC_SETTING && out.id == 9
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingFloating && out.value == ValueOn,
				"non-terminated floating slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 fullscreen 9 offEXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingResize, ValueDown };
		int rc = ipc_parse(raw, 19, &out);
		CHECK(rc == 1 && out.op == IPC_SETTING && out.id == 9
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingFullscreen && out.value == ValueOff,
				"non-terminated fullscreen slice parsed strictly by len");
	}
	{
		const char raw[] = "v1 resize 9 rightEXTRA";
		struct ipc_request out = { IPC_VIEW, 99, DWL_DIR_DOWN, 0xCAFEBABEu, SettingLayout, ValueTile };
		int rc = ipc_parse(raw, 17, &out);
		CHECK(rc == 1 && out.op == IPC_SETTING && out.id == 9
				&& out.direction == DWL_DIR_LEFT && out.mask == 0
				&& out.kind == SettingResize && out.value == ValueRight,
				"non-terminated resize slice parsed strictly by len");
	}
}

static void
test_invalid_strings(void)
{
	const struct {
		const char *name;
		const char *input;
	} bad[] = {
		{ "empty", "" },
		{ "space_only", " " },
		{ "version_only", "v1" },
		{ "version_trailing_space", "v1 " },
		{ "bad_version", "v2 clients" },
		{ "upper_version", "V1 clients" },
		{ "version_prefix", "v10 clients" },
		{ "leading_space", " v1 clients" },
		{ "double_space_op", "v1  clients" },
		{ "trailing_space_query", "v1 clients " },
		{ "trailing_newline_query", "v1 clients\n" },
		{ "trailing_crlf_query", "v1 clients\r\n" },
		{ "tab_separator", "v1\tclients" },
		{ "upper_op", "v1 Clients" },
		{ "upper_swap", "v1 SWAP 42 left" },
		{ "unknown_op", "v1 reloadx" },
		{ "extra_arg_query", "v1 clients 1" },
		{ "extra_space_query", "v1 tags extra" },
		{ "swap_no_args", "v1 swap" },
		{ "swap_space_only", "v1 swap " },
		{ "swap_missing_dir", "v1 swap 42" },
		{ "swap_missing_dir_space", "v1 swap 42 " },
		{ "focus_missing_dir", "v1 focus 1" },
		{ "swap_extra_arg", "v1 swap 42 left extra" },
		{ "swap_trailing_space", "v1 swap 42 left " },
		{ "swap_trailing_newline", "v1 swap 42 left\n" },
		{ "swap_double_space_id", "v1 swap  42 left" },
		{ "swap_double_space_dir", "v1 swap 42  left" },
		{ "id_zero", "v1 swap 0 left" },
		{ "id_double_zero", "v1 swap 00 left" },
		{ "id_leading_zero", "v1 swap 01 left" },
		{ "id_leading_zero_42", "v1 swap 042 left" },
		{ "id_plus", "v1 swap +42 left" },
		{ "id_minus", "v1 swap -1 left" },
		{ "id_hex", "v1 swap 0x2a left" },
		{ "id_alpha", "v1 swap 4a left" },
		{ "id_overflow_plus1", "v1 swap 18446744073709551616 left" },
		{ "id_overflow_last_digit", "v1 swap 18446744073709551620 left" },
		{ "id_overflow_20digits", "v1 swap 99999999999999999999 left" },
		{ "id_overflow_21digits", "v1 swap 184467440737095516150 left" },
		{ "bad_dir_upper", "v1 swap 42 Left" },
		{ "bad_dir_allcaps", "v1 swap 42 UP" },
		{ "bad_dir_word", "v1 swap 42 north" },
		{ "bad_dir_prefix", "v1 swap 42 lefty" },
		/* subscribe errors */
		{ "sub_upper", "v1 Subscribe" },
		{ "sub_trailing_space", "v1 subscribe " },
		{ "sub_trailing_nl", "v1 subscribe\n" },
		{ "config_bare", "v1 config" },
		{ "config_check", "v1 config check" },
		{ "config_space", "v1 config  show" },
		{ "config_extra", "v1 config show /tmp/file" },
		{ "config_trailing", "v1 config show " },
		{ "reload_path", "v1 reload /tmp/file" },
		{ "reload_space", "v1 reload " },
		{ "sub_extra_arg", "v1 subscribe state" },
		{ "sub_double_space", "v1  subscribe" },
		/* view errors */
		{ "view_upper", "v1 View 1 2" },
		{ "view_no_args", "v1 view" },
		{ "view_space_only", "v1 view " },
		{ "view_missing_mask", "v1 view 1" },
		{ "view_missing_mask_space", "v1 view 1 " },
		{ "view_extra_arg", "v1 view 1 2 3" },
		{ "view_trailing_space", "v1 view 1 2 " },
		{ "view_trailing_nl", "v1 view 1 2\n" },
		{ "view_double_space_id", "v1 view  1 2" },
		{ "view_double_space_mask", "v1 view 1  2" },
		{ "view_id_zero", "v1 view 0 1" },
		{ "view_id_leading_zero", "v1 view 01 1" },
		{ "view_id_overflow", "v1 view 18446744073709551616 1" },
		{ "view_id_minus", "v1 view -1 1" },
		{ "view_mask_zero", "v1 view 1 0" },
		{ "view_mask_double_zero", "v1 view 1 00" },
		{ "view_mask_leading_zero", "v1 view 1 01" },
		{ "view_mask_leading_zero_42", "v1 view 1 042" },
		{ "view_mask_plus", "v1 view 1 +2" },
		{ "view_mask_minus", "v1 view 1 -1" },
		{ "view_mask_hex", "v1 view 1 0x2" },
		{ "view_mask_alpha", "v1 view 1 2a" },
		{ "view_mask_u32_overflow", "v1 view 1 4294967296" },
		{ "view_mask_u32_overflow_hi", "v1 view 1 4294967300" },
		{ "view_mask_u64_max", "v1 view 1 18446744073709551615" },
		{ "view_mask_u64_overflow", "v1 view 1 18446744073709551616" },
		/* toggleview errors */
		{ "toggleview_upper", "v1 Toggleview 1 2" },
		{ "toggleview_allcaps", "v1 TOGGLEVIEW 1 2" },
		{ "toggleview_prefix", "v1 toggleviewx 1 2" },
		{ "toggleview_short", "v1 toggle 1 2" },
		{ "toggleview_no_args", "v1 toggleview" },
		{ "toggleview_space_only", "v1 toggleview " },
		{ "toggleview_missing_mask", "v1 toggleview 1" },
		{ "toggleview_missing_mask_space", "v1 toggleview 1 " },
		{ "toggleview_extra_arg", "v1 toggleview 1 2 3" },
		{ "toggleview_trailing_space", "v1 toggleview 1 2 " },
		{ "toggleview_trailing_nl", "v1 toggleview 1 2\n" },
		{ "toggleview_tab_sep", "v1 toggleview\t1 2" },
		{ "toggleview_double_space_op", "v1  toggleview 1 2" },
		{ "toggleview_double_space_id", "v1 toggleview  1 2" },
		{ "toggleview_double_space_mask", "v1 toggleview 1  2" },
		{ "toggleview_id_zero", "v1 toggleview 0 1" },
		{ "toggleview_id_leading_zero", "v1 toggleview 01 1" },
		{ "toggleview_id_plus", "v1 toggleview +1 1" },
		{ "toggleview_id_minus", "v1 toggleview -1 1" },
		{ "toggleview_id_hex", "v1 toggleview 0x1 1" },
		{ "toggleview_id_alpha", "v1 toggleview 1a 1" },
		{ "toggleview_id_overflow", "v1 toggleview 18446744073709551616 1" },
		{ "toggleview_mask_zero", "v1 toggleview 1 0" },
		{ "toggleview_mask_double_zero", "v1 toggleview 1 00" },
		{ "toggleview_mask_leading_zero", "v1 toggleview 1 01" },
		{ "toggleview_mask_leading_zero_42", "v1 toggleview 1 042" },
		{ "toggleview_mask_plus", "v1 toggleview 1 +2" },
		{ "toggleview_mask_minus", "v1 toggleview 1 -1" },
		{ "toggleview_mask_hex", "v1 toggleview 1 0x2" },
		{ "toggleview_mask_alpha", "v1 toggleview 1 2a" },
		{ "toggleview_mask_u32_overflow", "v1 toggleview 1 4294967296" },
		{ "toggleview_mask_u32_overflow_hi", "v1 toggleview 1 4294967300" },
		{ "toggleview_mask_u64_max", "v1 toggleview 1 18446744073709551615" },
		{ "toggleview_mask_u64_overflow", "v1 toggleview 1 18446744073709551616" },
		/* previous errors */
		{ "prev_upper", "v1 Previous 1" },
		{ "prev_allcaps", "v1 PREVIOUS 1" },
		{ "prev_prefix", "v1 previousx 1" },
		{ "prev_short", "v1 prev 1" },
		{ "prev_no_args", "v1 previous" },
		{ "prev_space_only", "v1 previous " },
		{ "prev_extra_mask", "v1 previous 1 2" },
		{ "prev_extra_zero", "v1 previous 1 0" },
		{ "prev_trailing_space", "v1 previous 1 " },
		{ "prev_trailing_nl", "v1 previous 1\n" },
		{ "prev_trailing_cr", "v1 previous 1\r" },
		{ "prev_tab_sep", "v1 previous\t1" },
		{ "prev_double_space_op", "v1  previous 1" },
		{ "prev_double_space_id", "v1 previous  1" },
		{ "prev_id_zero", "v1 previous 0" },
		{ "prev_id_double_zero", "v1 previous 00" },
		{ "prev_id_leading_zero", "v1 previous 01" },
		{ "prev_id_plus", "v1 previous +1" },
		{ "prev_id_minus", "v1 previous -1" },
		{ "prev_id_hex", "v1 previous 0x1" },
		{ "prev_id_alpha", "v1 previous 1a" },
		{ "prev_id_overflow_plus1", "v1 previous 18446744073709551616" },
		{ "prev_id_overflow_21digits", "v1 previous 184467440737095516150" },
		/* layout errors */
		{ "layout_upper", "v1 Layout 1 tile" },
		{ "layout_prefix", "v1 layouts 1 tile" },
		{ "layout_no_args", "v1 layout" },
		{ "layout_space_only", "v1 layout " },
		{ "layout_missing_val", "v1 layout 1" },
		{ "layout_missing_val_space", "v1 layout 1 " },
		{ "layout_extra_arg", "v1 layout 1 tile extra" },
		{ "layout_trailing_space", "v1 layout 1 tile " },
		{ "layout_trailing_nl", "v1 layout 1 tile\n" },
		{ "layout_tab_sep", "v1 layout\t1 tile" },
		{ "layout_double_space_id", "v1 layout  1 tile" },
		{ "layout_double_space_val", "v1 layout 1  tile" },
		{ "layout_id_zero", "v1 layout 0 tile" },
		{ "layout_id_leading_zero", "v1 layout 01 tile" },
		{ "layout_id_minus", "v1 layout -1 tile" },
		{ "layout_id_overflow", "v1 layout 18446744073709551616 tile" },
		{ "layout_val_upper", "v1 layout 1 Tile" },
		{ "layout_val_float_upper", "v1 layout 1 Floating" },
		{ "layout_val_on", "v1 layout 1 on" },
		{ "layout_val_toggle", "v1 layout 1 toggle" },
		{ "layout_val_left", "v1 layout 1 left" },
		{ "layout_val_centeredmaster", "v1 layout 1 centeredmaster" },
		{ "layout_val_prefix", "v1 layout 1 tilex" },
		/* gaps errors */
		{ "gaps_upper", "v1 Gaps 1 on" },
		{ "gaps_short", "v1 gap 1 on" },
		{ "gaps_no_args", "v1 gaps" },
		{ "gaps_missing_val", "v1 gaps 1" },
		{ "gaps_missing_val_space", "v1 gaps 1 " },
		{ "gaps_extra_arg", "v1 gaps 1 on extra" },
		{ "gaps_trailing_space", "v1 gaps 1 on " },
		{ "gaps_trailing_nl", "v1 gaps 1 on\n" },
		{ "gaps_double_space_id", "v1 gaps  1 on" },
		{ "gaps_double_space_val", "v1 gaps 1  on" },
		{ "gaps_id_zero", "v1 gaps 0 on" },
		{ "gaps_id_leading_zero", "v1 gaps 01 on" },
		{ "gaps_id_overflow", "v1 gaps 18446744073709551616 on" },
		{ "gaps_val_upper", "v1 gaps 1 ON" },
		{ "gaps_val_tile", "v1 gaps 1 tile" },
		{ "gaps_val_left", "v1 gaps 1 left" },
		{ "gaps_val_true", "v1 gaps 1 true" },
		{ "gaps_val_num", "v1 gaps 1 1" },
		/* floating errors */
		{ "floating_upper", "v1 Floating 1 on" },
		{ "floating_short", "v1 float 1 on" },
		{ "floating_no_args", "v1 floating" },
		{ "floating_missing_val", "v1 floating 1" },
		{ "floating_extra_arg", "v1 floating 1 toggle extra" },
		{ "floating_trailing_space", "v1 floating 1 off " },
		{ "floating_double_space_val", "v1 floating 1  off" },
		{ "floating_id_zero", "v1 floating 0 on" },
		{ "floating_id_leading_zero", "v1 floating 02 on" },
		{ "floating_id_alpha", "v1 floating 1a on" },
		{ "floating_id_overflow", "v1 floating 18446744073709551616 on" },
		{ "floating_val_upper", "v1 floating 1 Off" },
		{ "floating_val_floating", "v1 floating 1 floating" },
		{ "floating_val_left", "v1 floating 1 left" },
		{ "floating_val_previous", "v1 floating 1 previous" },
		/* fullscreen errors */
		{ "fullscreen_upper", "v1 Fullscreen 1 on" },
		{ "fullscreen_short", "v1 full 1 on" },
		{ "fullscreen_no_args", "v1 fullscreen" },
		{ "fullscreen_missing_val", "v1 fullscreen 1" },
		{ "fullscreen_extra_arg", "v1 fullscreen 1 on 1" },
		{ "fullscreen_trailing_nl", "v1 fullscreen 1 toggle\n" },
		{ "fullscreen_double_space_id", "v1 fullscreen  1 on" },
		{ "fullscreen_id_zero", "v1 fullscreen 0 on" },
		{ "fullscreen_id_leading_zero", "v1 fullscreen 01 on" },
		{ "fullscreen_id_plus", "v1 fullscreen +1 on" },
		{ "fullscreen_id_overflow", "v1 fullscreen 18446744073709551616 on" },
		{ "fullscreen_val_upper", "v1 fullscreen 1 Toggle" },
		{ "fullscreen_val_monocle", "v1 fullscreen 1 monocle" },
		{ "fullscreen_val_down", "v1 fullscreen 1 down" },
		{ "fullscreen_val_false", "v1 fullscreen 1 false" },
		/* resize errors */
		{ "resize_upper", "v1 Resize 1 left" },
		{ "resize_prefix", "v1 resizex 1 left" },
		{ "resize_no_args", "v1 resize" },
		{ "resize_space_only", "v1 resize " },
		{ "resize_missing_dir", "v1 resize 1" },
		{ "resize_missing_dir_space", "v1 resize 1 " },
		{ "resize_extra_arg", "v1 resize 1 left 10" },
		{ "resize_trailing_space", "v1 resize 1 left " },
		{ "resize_trailing_nl", "v1 resize 1 left\n" },
		{ "resize_double_space_id", "v1 resize  1 left" },
		{ "resize_double_space_dir", "v1 resize 1  left" },
		{ "resize_id_zero", "v1 resize 0 left" },
		{ "resize_id_leading_zero", "v1 resize 01 left" },
		{ "resize_id_hex", "v1 resize 0x1 left" },
		{ "resize_id_overflow", "v1 resize 18446744073709551616 left" },
		{ "resize_dir_upper", "v1 resize 1 Left" },
		{ "resize_dir_allcaps", "v1 resize 1 DOWN" },
		{ "resize_dir_on", "v1 resize 1 on" },
		{ "resize_dir_toggle", "v1 resize 1 toggle" },
		{ "resize_dir_tile", "v1 resize 1 tile" },
		{ "resize_dir_prefix", "v1 resize 1 lefty" },
	};
	size_t i;

	for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
		check_reject(bad[i].name, bad[i].input, strlen(bad[i].input));
}

static void
test_embedded_nul_and_bounds(void)
{
	const char nul_leading[] = "\0v1 clients";
	const char nul_mid_ver[] = "v1\0clients";
	const char nul_after_query[] = "v1 clients\0";
	const char nul_in_id[] = "v1 swap 4\0002 left";
	const char nul_after_id[] = "v1 swap 42\0 left";
	const char nul_after_dir[] = "v1 swap 42 left\0";
	const char nul_after_sub[] = "v1 subscribe\0";
	const char nul_view_id[] = "v1 view 1\0 2";
	const char nul_view_mask[] = "v1 view 1 2\0";
	const char nul_view_in_mask[] = "v1 view 1 \0002";
	const char nul_toggle_op[] = "v1 toggleview\0 1 2";
	const char nul_toggle_id[] = "v1 toggleview 1\0 2";
	const char nul_toggle_in_id[] = "v1 toggleview 1\0002 3";
	const char nul_toggle_in_mask[] = "v1 toggleview 1 \0002";
	const char nul_toggle_mask[] = "v1 toggleview 1 2\0";
	const char nul_prev_op[] = "v1 previous\0 1";
	const char nul_prev_before_id[] = "v1 previous \0001";
	const char nul_prev_in_id[] = "v1 previous 1\0002";
	const char nul_prev_after_id[] = "v1 previous 1\0";
	const char nul_layout_op[] = "v1 layout\0 1 tile";
	const char nul_layout_id[] = "v1 layout 1\0 tile";
	const char nul_layout_val[] = "v1 layout 1 tile\0";
	const char nul_gaps_in_val[] = "v1 gaps 1 o\0n";
	const char nul_floating_before_val[] = "v1 floating 1 \0on";
	const char nul_fullscreen_in_id[] = "v1 fullscreen 1\0002 on";
	const char nul_resize_after_dir[] = "v1 resize 1 left\0";
	char oversized[IPC_REQUEST_MAX + 2];
	struct ipc_request out = { IPC_TAGS, 123, DWL_DIR_RIGHT, 9, SettingResize, ValueDown };

	check_reject("nul_leading", nul_leading, sizeof(nul_leading) - 1);
	check_reject("nul_mid_ver", nul_mid_ver, sizeof(nul_mid_ver) - 1);
	check_reject("nul_after_query", nul_after_query, sizeof(nul_after_query) - 1);
	check_reject("nul_in_id", nul_in_id, sizeof(nul_in_id) - 1);
	check_reject("nul_after_id", nul_after_id, sizeof(nul_after_id) - 1);
	check_reject("nul_after_dir", nul_after_dir, sizeof(nul_after_dir) - 1);
	check_reject("nul_after_sub", nul_after_sub, sizeof(nul_after_sub) - 1);
	check_reject("nul_view_id", nul_view_id, sizeof(nul_view_id) - 1);
	check_reject("nul_view_mask", nul_view_mask, sizeof(nul_view_mask) - 1);
	check_reject("nul_view_in_mask", nul_view_in_mask, sizeof(nul_view_in_mask) - 1);
	check_reject("nul_toggle_op", nul_toggle_op, sizeof(nul_toggle_op) - 1);
	check_reject("nul_toggle_id", nul_toggle_id, sizeof(nul_toggle_id) - 1);
	check_reject("nul_toggle_in_id", nul_toggle_in_id, sizeof(nul_toggle_in_id) - 1);
	check_reject("nul_toggle_in_mask", nul_toggle_in_mask, sizeof(nul_toggle_in_mask) - 1);
	check_reject("nul_toggle_mask", nul_toggle_mask, sizeof(nul_toggle_mask) - 1);
	check_reject("nul_prev_op", nul_prev_op, sizeof(nul_prev_op) - 1);
	check_reject("nul_prev_before_id", nul_prev_before_id, sizeof(nul_prev_before_id) - 1);
	check_reject("nul_prev_in_id", nul_prev_in_id, sizeof(nul_prev_in_id) - 1);
	check_reject("nul_prev_after_id", nul_prev_after_id, sizeof(nul_prev_after_id) - 1);
	check_reject("nul_layout_op", nul_layout_op, sizeof(nul_layout_op) - 1);
	check_reject("nul_layout_id", nul_layout_id, sizeof(nul_layout_id) - 1);
	check_reject("nul_layout_val", nul_layout_val, sizeof(nul_layout_val) - 1);
	check_reject("nul_gaps_in_val", nul_gaps_in_val, sizeof(nul_gaps_in_val) - 1);
	check_reject("nul_floating_before_val", nul_floating_before_val, sizeof(nul_floating_before_val) - 1);
	check_reject("nul_fullscreen_in_id", nul_fullscreen_in_id, sizeof(nul_fullscreen_in_id) - 1);
	check_reject("nul_resize_after_dir", nul_resize_after_dir, sizeof(nul_resize_after_dir) - 1);

	/* Max-length invalid payload and oversized payload (> IPC_REQUEST_MAX) */
	memset(oversized, '9', sizeof(oversized));
	memcpy(oversized, "v1 previous ", 12);
	check_reject("max_len_prev_overflow", oversized, IPC_REQUEST_MAX);
	check_reject("oversized_prev", oversized, IPC_REQUEST_MAX + 1);

	memset(oversized, '9', sizeof(oversized));
	memcpy(oversized, "v1 layout ", 10);
	memcpy(oversized + IPC_REQUEST_MAX - 5, " tile", 5);
	check_reject("max_len_layout_overflow", oversized, IPC_REQUEST_MAX);
	check_reject("oversized_layout", oversized, IPC_REQUEST_MAX + 1);

	memset(oversized, 'a', sizeof(oversized));
	memcpy(oversized, "v1 clients", 10);
	check_reject("oversized", oversized, IPC_REQUEST_MAX + 1);

	/* NULL pointers */
	CHECK(ipc_parse(NULL, 10, &out) == 0 && out.op == IPC_TAGS
			&& out.id == 123 && out.direction == DWL_DIR_RIGHT && out.mask == 9
			&& out.kind == SettingResize && out.value == ValueDown,
			"NULL data rejected without mutation");
	CHECK(ipc_parse("v1 clients", 10, NULL) == 0, "NULL out rejected");
	CHECK(ipc_parse("v1 layout 1 tile", 16, NULL) == 0, "NULL out rejected for setting");
}

int
main(void)
{
	test_valid_cases();
	test_invalid_strings();
	test_embedded_nul_and_bounds();

	printf("ipc parse tests: %d checks, %d failures\n", g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
