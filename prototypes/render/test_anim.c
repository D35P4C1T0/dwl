/*
 * Deterministic unit tests for the standalone animation interpolation prototype
 * (Task B0).
 *
 * NOTE: These tests validate deterministic interpolation math, continuity on
 * interruption, frame-skip convergence, cancellation, and invalid-input
 * handling using caller-supplied monotonic timestamps. They do NOT measure GPU
 * rendering speed, presentation latency, or compositor frame pacing.
 */
#include "anim.h"

#include <limits.h>
#include <math.h>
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

static int
box_eq(struct anim_box a, struct anim_box b)
{
	return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

static int
near_d(double a, double b, double eps)
{
	return fabs(a - b) <= eps;
}

/* 1. Start, midpoint, end, and post-end sampling across all curves. */
static void
test_start_end_and_curves(void)
{
	static const struct {
		enum anim_curve curve;
		const char *name;
		int32_t mid_x;
		double mid_opacity;
	} cases[] = {
		/* Linear: u=0.5 -> e=0.5 */
		{ ANIM_CURVE_LINEAR, "linear", 500, 0.5 },
		/* Ease-out cubic: u=0.5 -> 1 - 0.5^3 = 0.875 */
		{ ANIM_CURVE_EASE_OUT_CUBIC, "ease_out_cubic", 875, 0.875 },
		/* Ease-in-out cubic: u=0.5 -> 0.5 */
		{ ANIM_CURVE_EASE_IN_OUT_CUBIC, "ease_in_out_cubic", 500, 0.5 },
		/* Hermite with m0=0: u=0.5 -> h01(0.5) = -0.25 + 0.75 = 0.5 */
		{ ANIM_CURVE_HERMITE, "hermite_rest", 500, 0.5 },
	};
	struct anim_state from = { { 0, 100, 400, 300 }, 0.0 };
	struct anim_state to = { { 1000, 500, 800, 600 }, 1.0 };
	size_t i;

	for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct anim_track t;
		struct anim_state s;
		uint64_t t0 = MS(1000);
		uint64_t dur = MS(200);

		CHECK(anim_init(&t, &from) == ANIM_OK, "init succeeds");
		CHECK(!anim_is_active(&t), "idle after init");
		CHECK(anim_start(&t, &from, &to, t0, dur, cases[i].curve) == ANIM_OK,
				"start succeeds");
		CHECK(anim_is_active(&t), "active after start");

		/* Exact start */
		CHECK(anim_sample(&t, t0, &s) == ANIM_OK, "sample at t0");
		CHECK(box_eq(s.box, from.box), "box equals from at t0");
		CHECK(near_d(s.opacity, 0.0, 1e-12), "opacity equals from at t0");
		CHECK(anim_is_active(&t), "still active at t0");

		/* Exact midpoint */
		CHECK(anim_sample(&t, t0 + MS(100), &s) == ANIM_OK, "sample at midpoint");
		CHECK(s.box.x == cases[i].mid_x, "midpoint x matches curve formula");
		CHECK(near_d(s.opacity, cases[i].mid_opacity, 1e-9),
				"midpoint opacity matches curve formula");
		CHECK(anim_is_active(&t), "still active at midpoint");

		/* Exact end */
		CHECK(anim_sample(&t, t0 + dur, &s) == ANIM_OK, "sample at end");
		CHECK(box_eq(s.box, to.box), "box equals exact target at end");
		CHECK(near_d(s.opacity, 1.0, 1e-12), "opacity equals exact target at end");
		CHECK(!anim_is_active(&t), "inactive at end");
		CHECK(t.status == ANIM_FINISHED, "status is FINISHED");

		/* Post-end sample remains latched at target and inactive */
		CHECK(anim_sample(&t, t0 + dur + MS(500), &s) == ANIM_OK, "sample after end");
		CHECK(box_eq(s.box, to.box), "box stays at target after end");
		CHECK(!anim_is_active(&t), "still inactive after end");
	}
}

/* 2. Zero duration (reduced motion / instant path) and no-op transition. */
static void
test_zero_duration_and_noop(void)
{
	struct anim_track t;
	struct anim_state from = { { 10, 20, 640, 480 }, 0.25 };
	struct anim_state to = { { 960, 0, 960, 1080 }, 1.0 };
	struct anim_state s;

	CHECK(anim_start(&t, &from, &to, MS(500), 0, ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK,
			"zero duration start succeeds");
	CHECK(!anim_is_active(&t), "zero duration is immediately inactive");
	CHECK(t.status == ANIM_FINISHED, "zero duration finishes immediately");
	CHECK(box_eq(t.current_state.box, to.box), "zero duration snaps box to target");
	CHECK(near_d(t.current_state.opacity, 1.0, 1e-12), "zero duration snaps opacity");

	CHECK(anim_sample(&t, MS(500), &s) == ANIM_OK, "sample after zero duration");
	CHECK(box_eq(s.box, to.box), "sampled box matches target");

	/* No-op transition (from == to) with non-zero duration schedules zero frames */
	CHECK(anim_start(&t, &to, &to, MS(600), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"no-op start succeeds");
	CHECK(!anim_is_active(&t), "no-op transition is immediately inactive");
	CHECK(t.status == ANIM_FINISHED, "no-op transition is FINISHED");

	/* Retarget with zero duration while active snaps immediately */
	CHECK(anim_start(&t, &from, &to, MS(700), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"restart active track");
	CHECK(anim_retarget(&t, &from, MS(750), 0, ANIM_CURVE_LINEAR) == ANIM_OK,
			"zero-duration retarget while active");
	CHECK(!anim_is_active(&t), "zero-duration retarget becomes inactive");
	CHECK(box_eq(t.current_state.box, from.box), "zero-duration retarget snaps to new target");
}

/* 3. Interrupted motion with continuous position (C0 for all curves, C1 for Hermite). */
static void
test_interrupted_motion_continuity(void)
{
	struct anim_track t;
	struct anim_state start = { { 0, 0, 500, 500 }, 1.0 };
	struct anim_state target_a = { { 1000, 0, 1000, 500 }, 0.5 };
	struct anim_state target_b = { { 200, 400, 600, 800 }, 1.0 };
	struct anim_state before, after, end_state;
	double pre_x, pre_vx;
	double post_x, post_vx;

	/* Part A: EASE_OUT_CUBIC interrupted at t=80ms (reversing x direction) */
	CHECK(anim_start(&t, &start, &target_a, MS(100), MS(200),
			ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK, "start ease-out");
	CHECK(anim_sample(&t, MS(180), &before) == ANIM_OK, "sample before interrupt");
	pre_x = t.cur_v.x;
	CHECK(pre_x > 0.0 && pre_x < 1000.0, "mid-flight position is strictly between start and target_a");

	CHECK(anim_retarget(&t, &target_b, MS(180), MS(200),
			ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK, "retarget mid-flight");
	CHECK(anim_is_active(&t), "active after retarget");
	CHECK(anim_sample(&t, MS(180), &after) == ANIM_OK, "sample immediately at interrupt time");
	CHECK(box_eq(before.box, after.box), "C0 box continuity at interrupt instant");
	CHECK(near_d(before.opacity, after.opacity, 1e-12), "C0 opacity continuity at interrupt");
	CHECK(near_d(t.cur_v.x, pre_x, 1e-12), "exact float position continuity at interrupt");

	/* Second interruption 50ms later, verifying no jump on double retarget */
	CHECK(anim_sample(&t, MS(230), &before) == ANIM_OK, "sample before 2nd interrupt");
	pre_x = t.cur_v.x;
	CHECK(anim_retarget(&t, &start, MS(230), MS(150),
			ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK, "second retarget");
	CHECK(anim_sample(&t, MS(230), &after) == ANIM_OK, "sample at 2nd interrupt");
	CHECK(box_eq(before.box, after.box), "C0 continuity on double retarget");
	CHECK(near_d(t.cur_v.x, pre_x, 1e-12), "exact float continuity on double retarget");

	/* Completes cleanly at exact final target */
	CHECK(anim_sample(&t, MS(380), &end_state) == ANIM_OK, "sample at final end");
	CHECK(box_eq(end_state.box, start.box), "converges to final target");
	CHECK(!anim_is_active(&t), "inactive after final end");

	/* Part B: HERMITE preserves both position AND velocity at interruption */
	CHECK(anim_start(&t, &start, &target_a, MS(1000), MS(200),
			ANIM_CURVE_HERMITE) == ANIM_OK, "start hermite");
	CHECK(anim_sample(&t, MS(1080), &before) == ANIM_OK, "sample hermite mid-flight");
	pre_x = t.cur_v.x;
	pre_vx = t.cur_vel.x;
	CHECK(pre_vx > 0.0, "positive velocity before reversal");

	CHECK(anim_retarget(&t, &start, MS(1080), MS(200),
			ANIM_CURVE_HERMITE) == ANIM_OK, "retarget hermite reversal");
	CHECK(anim_sample(&t, MS(1080), &after) == ANIM_OK, "sample hermite at reversal");
	post_x = t.cur_v.x;
	post_vx = t.cur_vel.x;
	CHECK(near_d(post_x, pre_x, 1e-9), "Hermite C0 position continuity");
	CHECK(near_d(post_vx, pre_vx, 1e-6), "Hermite C1 velocity continuity");

	/* Verify Hermite settles cleanly to exact target at end */
	CHECK(anim_sample(&t, MS(1280), &end_state) == ANIM_OK, "sample hermite end");
	CHECK(box_eq(end_state.box, start.box), "Hermite converges to exact target");
	CHECK(near_d(t.cur_vel.x, 0.0, 1e-9), "Hermite velocity settles to zero");

	/* Part C: Hermite reversal on shrinking width/opacity clamps output safely */
	{
		struct anim_state wide = { { 0, 0, 1000, 500 }, 1.0 };
		struct anim_state tiny = { { 0, 0, 10, 10 }, 0.05 };
		struct anim_state mid;

		CHECK(anim_start(&t, &wide, &tiny, MS(2000), MS(100),
				ANIM_CURVE_HERMITE) == ANIM_OK, "start fast shrink");
		CHECK(anim_sample(&t, MS(2050), &mid) == ANIM_OK, "sample fast shrink mid");
		/* Reverse to tiny with long duration so negative velocity causes dip */
		CHECK(anim_retarget(&t, &tiny, MS(2050), MS(500),
				ANIM_CURVE_HERMITE) == ANIM_OK, "retarget shrink with carry vel");
		CHECK(anim_sample(&t, MS(2150), &mid) == ANIM_OK, "sample during overshoot");
		CHECK(mid.box.width >= 0 && mid.box.height >= 0,
				"quantized box dimensions never go negative");
		CHECK(mid.opacity >= 0.0 && mid.opacity <= 1.0,
				"quantized opacity stays within [0, 1]");
		CHECK(anim_sample(&t, MS(2550), &end_state) == ANIM_OK, "sample after overshoot settle");
		CHECK(box_eq(end_state.box, tiny.box), "settles to exact tiny target");
	}
}

/* 4. Skipped frames: coarse stepping must match dense stepping and avoid overflow. */
static void
test_skipped_frames_and_u64_wrap(void)
{
	struct anim_track dense, coarse, huge;
	struct anim_state from = { { 50, 80, 300, 200 }, 0.2 };
	struct anim_state to = { { 1250, 680, 900, 700 }, 0.9 };
	struct anim_state s_dense, s_coarse, s_huge;
	uint64_t t0 = MS(2000);
	uint64_t dur = MS(250);
	uint64_t t_ms;
	uint64_t near_max = UINT64_MAX - MS(50);

	CHECK(anim_start(&dense, &from, &to, t0, dur, ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK,
			"start dense");
	CHECK(anim_start(&coarse, &from, &to, t0, dur, ANIM_CURVE_EASE_OUT_CUBIC) == ANIM_OK,
			"start coarse");

	/* Dense: step every 1ms up to 173ms */
	for (t_ms = 0; t_ms <= 173; t_ms++)
		CHECK(anim_sample(&dense, t0 + MS(t_ms), &s_dense) == ANIM_OK, "dense step");

	/* Coarse: skip directly from 0ms to 173ms (10+ missed 60Hz frames) */
	CHECK(anim_sample(&coarse, t0 + MS(173), &s_coarse) == ANIM_OK, "coarse skip to 173ms");
	CHECK(box_eq(s_dense.box, s_coarse.box), "skipped frames produce identical box");
	CHECK(near_d(s_dense.opacity, s_coarse.opacity, 1e-12),
			"skipped frames produce identical opacity");

	/* Single massive stall jump (5 seconds past end) lands on exact target */
	CHECK(anim_sample(&coarse, t0 + MS(5000), &s_coarse) == ANIM_OK, "stall jump past end");
	CHECK(box_eq(s_coarse.box, to.box), "stall jump lands on exact target");
	CHECK(!anim_is_active(&coarse), "inactive after stall jump");

	/* Timestamp near UINT64_MAX: start_ns + duration_ns would overflow uint64_t,
	 * but elapsed = now_ns - start_ns remains safe. */
	CHECK(anim_start(&huge, &from, &to, near_max, MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"start near UINT64_MAX");
	CHECK(anim_sample(&huge, near_max + MS(25), &s_huge) == ANIM_OK,
			"sample near UINT64_MAX without overflow");
	CHECK(s_huge.box.x == 200, "25/200 linear x == 50 + 150 = 200");
	CHECK(anim_is_active(&huge), "still active near UINT64_MAX");
}

/* 5. Cancellation modes (lock snap, freeze at current, revert to start). */
static void
test_cancellation(void)
{
	struct anim_track t;
	struct anim_state from = { { 0, 0, 400, 400 }, 0.0 };
	struct anim_state to = { { 800, 400, 800, 600 }, 1.0 };
	struct anim_state mid, out, later;

	/* Mode 1: SNAP_TARGET (used on session lock / output disable) */
	CHECK(anim_start(&t, &from, &to, MS(100), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"start for snap_target cancel");
	CHECK(anim_sample(&t, MS(150), &mid) == ANIM_OK, "sample mid before snap_target");
	CHECK(anim_cancel(&t, ANIM_CANCEL_SNAP_TARGET, MS(150), &out) == ANIM_OK,
			"cancel snap_target");
	CHECK(!anim_is_active(&t), "inactive after snap_target cancel");
	CHECK(t.status == ANIM_CANCELLED, "status is CANCELLED");
	CHECK(box_eq(out.box, to.box), "snap_target jumps to target");
	CHECK(anim_sample(&t, MS(250), &later) == ANIM_OK, "sample after cancel");
	CHECK(box_eq(later.box, to.box), "stays latched at target after cancel");

	/* Mode 2: STOP_AT_CURRENT (freeze mid-flight) */
	CHECK(anim_start(&t, &from, &to, MS(100), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"start for stop_at_current cancel");
	CHECK(anim_cancel(&t, ANIM_CANCEL_STOP_AT_CURRENT, MS(150), &out) == ANIM_OK,
			"cancel stop_at_current at 25%");
	CHECK(!anim_is_active(&t), "inactive after stop_at_current cancel");
	CHECK(out.box.x == 200 && out.box.y == 100, "frozen at exact 25% position");
	CHECK(anim_sample(&t, MS(300), &later) == ANIM_OK, "sample after freeze");
	CHECK(box_eq(later.box, out.box), "remains frozen on later samples");

	/* Mode 3: SNAP_START (overview cancel restoring original viewport) */
	CHECK(anim_start(&t, &from, &to, MS(100), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"start for snap_start cancel");
	CHECK(anim_sample(&t, MS(200), &mid) == ANIM_OK, "advance to midpoint");
	CHECK(anim_cancel(&t, ANIM_CANCEL_SNAP_START, MS(200), &out) == ANIM_OK,
			"cancel snap_start");
	CHECK(!anim_is_active(&t), "inactive after snap_start cancel");
	CHECK(box_eq(out.box, from.box), "reverts to starting box");
}

/* 6. Invalid inputs, negative dimensions, backward timestamps, and extreme bounds. */
static void
test_invalid_inputs_and_bounds(void)
{
	struct anim_track t;
	struct anim_state valid = { { 0, 0, 100, 100 }, 1.0 };
	struct anim_state target = { { 100, 100, 200, 200 }, 0.5 };
	struct anim_state neg_w = { { 0, 0, -1, 100 }, 1.0 };
	struct anim_state neg_h = { { 0, 0, 100, -5 }, 1.0 };
	struct anim_state bad_op_hi = { { 0, 0, 100, 100 }, 1.5 };
	struct anim_state bad_op_lo = { { 0, 0, 100, 100 }, -0.1 };
	struct anim_state bad_op_nan = { { 0, 0, 100, 100 }, NAN };
	struct anim_state bad_op_inf = { { 0, 0, 100, 100 }, INFINITY };
	struct anim_state extreme_from = { { INT32_MIN, -1000000, 0, 0 }, 0.0 };
	struct anim_state extreme_to = { { INT32_MAX, 1000000, INT32_MAX, 10000 }, 1.0 };
	struct anim_state s;

	/* NULL arguments */
	CHECK(anim_validate_state(NULL) == ANIM_ERR_INVALID_ARG, "validate NULL");
	CHECK(anim_init(NULL, &valid) == ANIM_ERR_INVALID_ARG, "init NULL track");
	CHECK(anim_init(&t, NULL) == ANIM_ERR_INVALID_ARG, "init NULL state");
	CHECK(anim_start(NULL, &valid, &target, 0, MS(100), ANIM_CURVE_LINEAR)
			== ANIM_ERR_INVALID_ARG, "start NULL track");
	CHECK(anim_sample(NULL, MS(100), &s) == ANIM_ERR_INVALID_ARG, "sample NULL track");
	CHECK(anim_cancel(NULL, ANIM_CANCEL_SNAP_TARGET, 0, &s) == ANIM_ERR_INVALID_ARG,
			"cancel NULL track");
	CHECK(!anim_is_active(NULL), "is_active(NULL) == 0");

	/* Negative dimensions */
	CHECK(anim_validate_state(&neg_w) == ANIM_ERR_INVALID_BOX, "reject negative width");
	CHECK(anim_validate_state(&neg_h) == ANIM_ERR_INVALID_BOX, "reject negative height");
	CHECK(anim_start(&t, &neg_w, &target, MS(10), MS(100), ANIM_CURVE_LINEAR)
			== ANIM_ERR_INVALID_BOX, "start rejects negative from width");
	CHECK(anim_start(&t, &valid, &neg_h, MS(10), MS(100), ANIM_CURVE_LINEAR)
			== ANIM_ERR_INVALID_BOX, "start rejects negative to height");

	/* Invalid opacity */
	CHECK(anim_validate_state(&bad_op_hi) == ANIM_ERR_INVALID_OPACITY, "reject opacity > 1");
	CHECK(anim_validate_state(&bad_op_lo) == ANIM_ERR_INVALID_OPACITY, "reject opacity < 0");
	CHECK(anim_validate_state(&bad_op_nan) == ANIM_ERR_INVALID_OPACITY, "reject NaN opacity");
	CHECK(anim_validate_state(&bad_op_inf) == ANIM_ERR_INVALID_OPACITY, "reject Inf opacity");

	/* Invalid curve and excessive duration */
	CHECK(anim_start(&t, &valid, &target, MS(10), MS(100), (enum anim_curve)99)
			== ANIM_ERR_INVALID_CURVE, "reject unknown curve enum");
	CHECK(anim_start(&t, &valid, &target, MS(10), ANIM_MAX_DURATION_NS + 1,
			ANIM_CURVE_LINEAR) == ANIM_ERR_INVALID_DURATION,
			"reject duration > ANIM_MAX_DURATION_NS");

	/* Backward timestamps and rejected retarget must not corrupt active track */
	CHECK(anim_start(&t, &valid, &target, MS(500), MS(200), ANIM_CURVE_LINEAR) == ANIM_OK,
			"start valid track at 500ms");
	CHECK(anim_sample(&t, MS(499), &s) == ANIM_ERR_TIME_BACKWARD,
			"reject sample before start_ns");
	CHECK(anim_sample(&t, MS(550), &s) == ANIM_OK, "advance to 550ms");
	CHECK(anim_sample(&t, MS(540), &s) == ANIM_ERR_TIME_BACKWARD,
			"reject non-monotonic sample < last_sample_ns");
	CHECK(anim_retarget(&t, &neg_w, MS(560), MS(100), ANIM_CURVE_LINEAR)
			== ANIM_ERR_INVALID_BOX, "reject invalid retarget");
	CHECK(anim_is_active(&t) && t.last_sample_ns == MS(550),
			"rejected retarget leaves active track unchanged");
	CHECK(anim_cancel(&t, (enum anim_cancel_mode)42, MS(560), &s)
			== ANIM_ERR_INVALID_ARG, "reject invalid cancel mode");
	CHECK(anim_is_active(&t), "invalid cancel mode leaves active track unchanged");

	/* Extreme signed 32-bit coordinate span (INT32_MIN -> INT32_MAX) without UB */
	CHECK(anim_start(&t, &extreme_from, &extreme_to, MS(1000), MS(100),
			ANIM_CURVE_LINEAR) == ANIM_OK, "start INT32_MIN..INT32_MAX span");
	CHECK(anim_sample(&t, MS(1050), &s) == ANIM_OK, "sample midpoint of INT32 span");
	CHECK(s.box.x == 0 || s.box.x == -1, "midpoint of INT32_MIN..INT32_MAX near 0 without overflow");
	CHECK(s.box.width >= 0 && s.box.height >= 0, "extreme midpoint dimensions non-negative");
	CHECK(anim_sample(&t, MS(1100), &s) == ANIM_OK, "sample end of INT32 span");
	CHECK(box_eq(s.box, extreme_to.box), "extreme span lands on exact INT32_MAX target");
}

int
main(void)
{
	test_start_end_and_curves();
	test_zero_duration_and_noop();
	test_interrupted_motion_continuity();
	test_skipped_frames_and_u64_wrap();
	test_cancellation();
	test_invalid_inputs_and_bounds();

	printf("prototypes/render/test_anim: %d checks, %d failures (deterministic math only; not frame performance)\n",
			g_checks, g_failures);
	return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
