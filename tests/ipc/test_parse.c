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
	};
	struct ipc_request out = sentinel;
	int rc = parse_exact(bytes, len, &out);

	CHECK(rc == 0, "%s: expected failure, got %d", name, rc);
	CHECK(out.op == sentinel.op && out.id == sentinel.id
			&& out.direction == sentinel.direction
			&& out.mask == sentinel.mask,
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
	} cases[] = {
		{ "v1 clients", IPC_CLIENTS, 0, DWL_DIR_LEFT, 0 },
		{ "v1 outputs", IPC_OUTPUTS, 0, DWL_DIR_LEFT, 0 },
		{ "v1 tags", IPC_TAGS, 0, DWL_DIR_LEFT, 0 },
		{ "v1 bindings", IPC_BINDINGS, 0, DWL_DIR_LEFT, 0 },
		{ "v1 capabilities", IPC_CAPABILITIES, 0, DWL_DIR_LEFT, 0 },
		{ "v1 subscribe", IPC_SUBSCRIBE, 0, DWL_DIR_LEFT, 0 },
		{ "v1 focus 1 left", IPC_FOCUS, 1, DWL_DIR_LEFT, 0 },
		{ "v1 focus 42 right", IPC_FOCUS, 42, DWL_DIR_RIGHT, 0 },
		{ "v1 swap 999 up", IPC_SWAP, 999, DWL_DIR_UP, 0 },
		{ "v1 swap 18446744073709551615 down", IPC_SWAP, UINT64_MAX, DWL_DIR_DOWN, 0 },
		{ "v1 focus 10000000000000000000 left", IPC_FOCUS, 10000000000000000000ULL, DWL_DIR_LEFT, 0 },
		{ "v1 view 1 1", IPC_VIEW, 1, DWL_DIR_LEFT, 1 },
		{ "v1 view 42 511", IPC_VIEW, 42, DWL_DIR_LEFT, 511 },
		{ "v1 view 18446744073709551615 4294967295", IPC_VIEW, UINT64_MAX, DWL_DIR_LEFT, UINT32_MAX },
	};
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct ipc_request out = { IPC_SWAP, 77, DWL_DIR_UP, 0x12345678u };
		size_t len = strlen(cases[i].input);
		int rc = parse_exact(cases[i].input, len, &out);

		CHECK(rc == 1, "valid[%s]: expected 1, got %d", cases[i].input, rc);
		CHECK(out.op == cases[i].op && out.id == cases[i].id
				&& out.direction == cases[i].dir
				&& out.mask == cases[i].mask,
				"valid[%s]: got (op=%d id=%llu dir=%d mask=%u)",
				cases[i].input, (int)out.op,
				(unsigned long long)out.id, (int)out.direction, out.mask);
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
		{ "unknown_op", "v1 reload" },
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
	char oversized[IPC_REQUEST_MAX + 2];
	struct ipc_request out = { IPC_TAGS, 123, DWL_DIR_RIGHT, 9 };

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

	/* Oversized payload (> IPC_REQUEST_MAX) rejected without mutation */
	memset(oversized, 'a', sizeof(oversized));
	memcpy(oversized, "v1 clients", 10);
	check_reject("oversized", oversized, IPC_REQUEST_MAX + 1);

	/* NULL pointers */
	CHECK(ipc_parse(NULL, 10, &out) == 0 && out.op == IPC_TAGS
			&& out.id == 123 && out.direction == DWL_DIR_RIGHT && out.mask == 9,
			"NULL data rejected without mutation");
	CHECK(ipc_parse("v1 clients", 10, NULL) == 0, "NULL out rejected");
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
