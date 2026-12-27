/*
 * Deterministic unit tests for src/render/pacing.c (Task B1).
 */
#include "pacing.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define MS(n) ((uint64_t)(n) * UINT64_C(1000000))

static int g_checks = 0;
static int g_failures = 0;

static void
check(int cond, const char *desc, int line)
{
	g_checks++;
	if (!cond) {
		fprintf(stderr, "FAIL [line %d]: %s\n", line, desc);
		g_failures++;
	}
}

#define CHECK(cond, desc) check((cond), (desc), __LINE__)

/* 1. Empty state, single sample, steady 60 Hz, and exact nearest-rank percentiles. */
static void
test_basic_and_percentiles(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;
	uint64_t t = MS(1000);
	uint64_t refresh = UINT64_C(16666667);
	unsigned int i;

	render_pacing_init(&p);
	CHECK(render_pacing_stats(&p, &s), "stats on empty accumulator");
	CHECK(s.window_capacity == RENDER_PACING_WINDOW, "window capacity reported");
	CHECK(s.window_samples == 0, "zero window samples initially");
	CHECK(s.presented_count == 0 && s.discarded_count == 0, "zero counts initially");
	CHECK(s.p50_ns == 0 && s.p95_ns == 0 && s.p99_ns == 0, "zero percentiles initially");

	/* First presented event establishes baseline timestamp, no interval yet. */
	CHECK(render_pacing_record(&p, t, true, refresh) == RENDER_PACING_OK, "first present");
	CHECK(render_pacing_stats(&p, &s), "stats after 1 present");
	CHECK(s.presented_count == 1 && s.interval_count == 0 && s.window_samples == 0,
			"1 present yields 0 intervals");
	CHECK(s.last_refresh_ns == refresh, "last_refresh_ns recorded");

	/* Record 100 intervals of 1ms..100ms in reverse order to exercise sorting. */
	for (i = 100; i >= 1; i--) {
		t += MS(i);
		CHECK(render_pacing_record(&p, t, true, refresh) == RENDER_PACING_OK,
				"record interval");
	}
	CHECK(render_pacing_stats(&p, &s), "stats after 100 intervals");
	CHECK(s.presented_count == 101, "101 presented events");
	CHECK(s.interval_count == 100 && s.window_samples == 100, "100 intervals");
	CHECK(s.min_ns == MS(1), "min == 1ms");
	CHECK(s.p50_ns == MS(50), "p50 == 50ms");
	CHECK(s.p95_ns == MS(95), "p95 == 95ms");
	CHECK(s.p99_ns == MS(99), "p99 == 99ms");
	CHECK(s.max_ns == MS(100), "max == 100ms");
	/* Threshold is 16666667 + 8333333 = 25000000ns (25ms); 26ms..100ms = 75 misses. */
	CHECK(s.over_refresh_count == 75, "over_refresh_count counts strictly > 1.5x refresh");
}

/* 2. Equal and backward timestamps must be rejected without corrupting state. */
static void
test_equal_and_backward_timestamps(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;

	render_pacing_init(&p);
	CHECK(render_pacing_record(&p, MS(500), true, MS(16)) == RENDER_PACING_OK,
			"baseline at 500ms");
	CHECK(render_pacing_record(&p, MS(516), true, MS(16)) == RENDER_PACING_OK,
			"valid 16ms step");

	/* Equal timestamp */
	CHECK(render_pacing_record(&p, MS(516), true, MS(8)) == RENDER_PACING_NON_MONOTONIC,
			"equal timestamp rejected");
	/* Backward timestamp */
	CHECK(render_pacing_record(&p, MS(400), true, MS(8)) == RENDER_PACING_NON_MONOTONIC,
			"backward timestamp rejected");
	CHECK(render_pacing_record(&p, 0, true, MS(8)) == RENDER_PACING_NON_MONOTONIC,
			"zero backward timestamp rejected");

	/* Next valid timestamp still measures from 516ms with 16ms refresh intact */
	CHECK(render_pacing_record(&p, MS(532), true, MS(16)) == RENDER_PACING_OK,
			"subsequent forward timestamp succeeds");
	CHECK(render_pacing_stats(&p, &s), "stats after non-monotonic rejections");
	CHECK(s.presented_count == 3, "only valid presents increment presented_count");
	CHECK(s.interval_count == 2 && s.window_samples == 2, "only 2 valid intervals");
	CHECK(s.non_monotonic_count == 2 + 1, "3 non-monotonic events counted");
	CHECK(s.min_ns == MS(16) && s.max_ns == MS(16), "interval ring uncorrupted");
	CHECK(s.last_refresh_ns == MS(16), "rejected event did not overwrite refresh");
}

/* 3. Dropped/discarded events before, during, and consecutively between presents. */
static void
test_dropped_events(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;

	render_pacing_init(&p);

	/* Discarded event before first present (often has when=0 in wlroots) */
	CHECK(render_pacing_record(&p, 0, false, 0) == RENDER_PACING_DISCARDED,
			"leading discarded event");
	CHECK(render_pacing_stats(&p, &s), "stats after leading discard");
	CHECK(s.discarded_count == 1 && s.presented_count == 0 && s.window_samples == 0,
			"leading discard leaves baseline unset");

	/* Present at 100ms, then two discarded events (one with bogus 0 timestamp),
	 * then present at 148ms -> interval is 48ms (over 1.5x 16ms refresh). */
	CHECK(render_pacing_record(&p, MS(100), true, MS(16)) == RENDER_PACING_OK,
			"present at 100ms");
	CHECK(render_pacing_record(&p, 0, false, 0) == RENDER_PACING_DISCARDED,
			"mid-stream discard 1");
	CHECK(render_pacing_record(&p, MS(50), false, 0) == RENDER_PACING_DISCARDED,
			"mid-stream discard 2");
	CHECK(render_pacing_record(&p, MS(148), true, MS(16)) == RENDER_PACING_OK,
			"present after drops at 148ms");

	CHECK(render_pacing_stats(&p, &s), "stats after drops");
	CHECK(s.discarded_count == 3, "3 discarded events counted");
	CHECK(s.presented_count == 2, "2 presented events counted");
	CHECK(s.interval_count == 1 && s.window_samples == 1, "1 interval spanning drops");
	CHECK(s.p50_ns == MS(48) && s.max_ns == MS(48), "gap across drops is 48ms");
	CHECK(s.over_refresh_count == 1, "48ms gap counted as over refresh");
}

/* 4. Variable refresh (refresh_ns == 0 and changing refresh predictions). */
static void
test_variable_refresh(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;

	render_pacing_init(&p);

	/* Unknown refresh (0, e.g. VRR or headless): long intervals must not
	 * fabricate missed refreshes. */
	CHECK(render_pacing_record(&p, MS(100), true, 0) == RENDER_PACING_OK, "vrr t0");
	CHECK(render_pacing_record(&p, MS(150), true, 0) == RENDER_PACING_OK, "vrr 50ms");
	CHECK(render_pacing_record(&p, MS(158), true, MS(8)) == RENDER_PACING_OK,
			"vrr 8ms, switches to 125Hz prediction");
	/* Next interval is 13ms against previous prediction of 8ms (> 12ms -> over) */
	CHECK(render_pacing_record(&p, MS(171), true, MS(16)) == RENDER_PACING_OK,
			"13ms against 8ms prediction");
	/* Next interval is 16ms against previous prediction of 16ms (not over) */
	CHECK(render_pacing_record(&p, MS(187), true, MS(7)) == RENDER_PACING_OK,
			"16ms against 16ms prediction");

	CHECK(render_pacing_stats(&p, &s), "stats for variable refresh");
	CHECK(s.window_samples == 4, "4 VRR intervals recorded");
	CHECK(s.min_ns == MS(8) && s.max_ns == MS(50), "min/max reflect true intervals");
	CHECK(s.over_refresh_count == 1, "only 13ms vs 8ms counted as over refresh");
	CHECK(s.last_refresh_ns == MS(7), "last_refresh_ns updated to latest");
}

/* 5. Ring-buffer wraparound and UINT64_MAX timestamp/refresh boundary safety. */
static void
test_wraparound_and_u64_bounds(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;
	uint64_t t = MS(10);
	size_t i;

	render_pacing_init(&p);
	CHECK(render_pacing_record(&p, t, true, MS(16)) == RENDER_PACING_OK, "start");

	/* Fill first window with 100ms stalls, then overwrite completely with
	 * RENDER_PACING_WINDOW intervals of 8ms so old stalls are evicted. */
	for (i = 0; i < 64; i++) {
		t += MS(100);
		CHECK(render_pacing_record(&p, t, true, MS(16)) == RENDER_PACING_OK,
				"record old stall");
	}
	for (i = 0; i < RENDER_PACING_WINDOW; i++) {
		t += MS(8);
		CHECK(render_pacing_record(&p, t, true, MS(8)) == RENDER_PACING_OK,
				"overwrite with 8ms");
	}

	CHECK(render_pacing_stats(&p, &s), "stats after full ring wraparound");
	CHECK(s.window_samples == RENDER_PACING_WINDOW, "window capped at RENDER_PACING_WINDOW");
	CHECK(s.interval_count == 64 + RENDER_PACING_WINDOW, "cumulative interval_count grows");
	CHECK(s.min_ns == MS(8) && s.max_ns == MS(8) && s.p99_ns == MS(8),
			"evicted 100ms stalls no longer affect active window percentiles");

	/* Near UINT64_MAX timestamp and huge refresh_ns without unsigned overflow */
	render_pacing_reset(&p);
	CHECK(render_pacing_record(&p, UINT64_MAX - 100u, true, UINT64_MAX - 10u)
			== RENDER_PACING_OK, "high u64 baseline");
	CHECK(render_pacing_record(&p, UINT64_MAX - 20u, true, UINT64_MAX)
			== RENDER_PACING_OK, "high u64 delta 80ns");
	CHECK(render_pacing_record(&p, UINT64_MAX, true, 0)
			== RENDER_PACING_OK, "exact UINT64_MAX timestamp");
	CHECK(render_pacing_stats(&p, &s), "stats near UINT64_MAX");
	CHECK(s.window_samples == 2, "2 intervals near UINT64_MAX");
	CHECK(s.min_ns == 20u && s.max_ns == 80u, "exact deltas near UINT64_MAX");
	CHECK(s.over_refresh_count == 0, "huge refresh_ns did not overflow threshold");
}

/* 6. Independent outputs and reset on output change. */
static void
test_independent_outputs_and_reset(void)
{
	struct render_pacing out_a, out_b;
	struct render_pacing_stats sa, sb;

	render_pacing_init(&out_a);
	render_pacing_init(&out_b);

	/* Interleave 60Hz output A and 144Hz output B */
	CHECK(render_pacing_record(&out_a, MS(100), true, MS(16)) == RENDER_PACING_OK, "A0");
	CHECK(render_pacing_record(&out_b, MS(100), true, MS(7)) == RENDER_PACING_OK, "B0");
	CHECK(render_pacing_record(&out_b, MS(107), true, MS(7)) == RENDER_PACING_OK, "B1");
	CHECK(render_pacing_record(&out_a, MS(116), true, MS(16)) == RENDER_PACING_OK, "A1");
	CHECK(render_pacing_record(&out_b, 0, false, 0) == RENDER_PACING_DISCARDED, "B drop");
	CHECK(render_pacing_record(&out_b, MS(121), true, MS(7)) == RENDER_PACING_OK, "B2");
	CHECK(render_pacing_record(&out_a, MS(132), true, MS(16)) == RENDER_PACING_OK, "A2");

	CHECK(render_pacing_stats(&out_a, &sa), "stats A");
	CHECK(render_pacing_stats(&out_b, &sb), "stats B");
	CHECK(sa.presented_count == 3 && sa.discarded_count == 0 && sa.p50_ns == MS(16),
			"output A unaffected by output B");
	CHECK(sb.presented_count == 3 && sb.discarded_count == 1 && sb.max_ns == MS(14),
			"output B unaffected by output A");

	/* Resetting output A (e.g., mode change) clears A only and accepts a lower timestamp */
	render_pacing_reset(&out_a);
	CHECK(render_pacing_record(&out_a, MS(5), true, MS(8)) == RENDER_PACING_OK,
			"A accepts fresh baseline after reset");
	CHECK(render_pacing_record(&out_a, MS(13), true, MS(8)) == RENDER_PACING_OK,
			"A records new 8ms mode");
	CHECK(render_pacing_stats(&out_a, &sa), "stats A post-reset");
	CHECK(render_pacing_stats(&out_b, &sb), "stats B post-reset of A");
	CHECK(sa.presented_count == 2 && sa.interval_count == 1 && sa.p50_ns == MS(8),
			"A reset cleanly");
	CHECK(sb.presented_count == 3 && sb.discarded_count == 1,
			"B completely unchanged by A reset");
}

/* 7. Invalid inputs and timespec conversion boundaries. */
static void
test_invalid_inputs_and_timespec(void)
{
	struct render_pacing p;
	struct render_pacing_stats s;
	uint64_t ns = 0;

	render_pacing_init(NULL);
	render_pacing_reset(NULL);
	CHECK(render_pacing_record(NULL, MS(10), true, MS(16)) == RENDER_PACING_ERR_INVALID,
			"record(NULL) fails");
	CHECK(!render_pacing_stats(NULL, &s), "stats(NULL, out) fails");
	render_pacing_init(&p);
	CHECK(!render_pacing_stats(&p, NULL), "stats(p, NULL) fails");

	/* timespec_to_ns valid and invalid inputs */
	CHECK(render_pacing_timespec_to_ns(0, 0, &ns) && ns == 0, "0s 0ns");
	CHECK(render_pacing_timespec_to_ns(12, 345678901, &ns)
			&& ns == UINT64_C(12345678901), "12.345678901s");
	CHECK(!render_pacing_timespec_to_ns(-1, 0, &ns), "reject negative sec");
	CHECK(!render_pacing_timespec_to_ns(0, -1, &ns), "reject negative nsec");
	CHECK(!render_pacing_timespec_to_ns(0, 1000000000, &ns), "reject nsec == 1e9");
	CHECK(!render_pacing_timespec_to_ns(INT64_MAX, 0, &ns), "reject sec overflow");
	CHECK(!render_pacing_timespec_to_ns(1, 0, NULL), "reject NULL out_ns");
}

int
main(void)
{
	test_basic_and_percentiles();
	test_equal_and_backward_timestamps();
	test_dropped_events();
	test_variable_refresh();
	test_wraparound_and_u64_bounds();
	test_independent_outputs_and_reset();
	test_invalid_inputs_and_timespec();

	printf("tests/pacing/test_pacing: %d checks, %d failures\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
