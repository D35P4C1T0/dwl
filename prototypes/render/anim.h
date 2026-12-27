/*
 * Standalone monotonic animation / interpolation prototype for dwl (Task B0).
 *
 * Pure C, no wlroots or GPU dependency. All time values are caller-supplied
 * monotonic timestamps in nanoseconds (e.g., from CLOCK_MONOTONIC or
 * wlr_output_event_present.when).
 */
#ifndef DWL_PROTOTYPE_ANIM_H
#define DWL_PROTOTYPE_ANIM_H

#include <stdint.h>

/* Upper bound on a single animation duration (10 seconds) to prevent runaway
 * frame loops from misconfigured durations. */
#define ANIM_MAX_DURATION_NS (UINT64_C(10) * UINT64_C(1000000000))

/* Integer geometry box matching wlr_box conventions (signed origin,
 * non-negative width and height). */
struct anim_box {
	int32_t x;
	int32_t y;
	int32_t width;
	int32_t height;
};

/* Visual state animated by the compositor without re-configuring clients. */
struct anim_state {
	struct anim_box box;
	double opacity; /* [0.0, 1.0] */
};

enum anim_curve {
	ANIM_CURVE_LINEAR = 0,
	ANIM_CURVE_EASE_OUT_CUBIC,
	ANIM_CURVE_EASE_IN_OUT_CUBIC,
	ANIM_CURVE_HERMITE,
};

enum anim_status {
	ANIM_IDLE = 0,
	ANIM_ACTIVE,
	ANIM_FINISHED,
	ANIM_CANCELLED,
};

enum anim_cancel_mode {
	ANIM_CANCEL_SNAP_TARGET = 0, /* Snap immediately to target (e.g. lock) */
	ANIM_CANCEL_STOP_AT_CURRENT, /* Freeze at current sampled position */
	ANIM_CANCEL_SNAP_START,      /* Revert to starting state (e.g. cancel overview) */
};

enum anim_error {
	ANIM_OK = 0,
	ANIM_ERR_INVALID_ARG = -1,
	ANIM_ERR_INVALID_BOX = -2,
	ANIM_ERR_INVALID_OPACITY = -3,
	ANIM_ERR_INVALID_CURVE = -4,
	ANIM_ERR_INVALID_DURATION = -5,
	ANIM_ERR_TIME_BACKWARD = -6,
};

/* Floating-point working state for continuous retargeting and Hermite tangents. */
struct anim_vec5 {
	double x;
	double y;
	double w;
	double h;
	double opacity;
};

struct anim_track {
	enum anim_status status;
	enum anim_curve curve;

	uint64_t start_ns;
	uint64_t duration_ns;
	uint64_t last_sample_ns;
	int has_sampled;

	struct anim_state from_state;
	struct anim_state to_state;
	struct anim_state current_state;

	struct anim_vec5 from_v;
	struct anim_vec5 to_v;
	struct anim_vec5 cur_v;
	struct anim_vec5 start_vel; /* units per second at start_ns */
	struct anim_vec5 cur_vel;   /* units per second at last sample */
};

/* Validate a visual state (non-negative box dimensions, finite opacity in [0, 1]). */
enum anim_error anim_validate_state(const struct anim_state *state);

/* Initialize a track at rest with the given initial state. */
enum anim_error anim_init(struct anim_track *track, const struct anim_state *initial);

/* Start a new transition from explicit `from` to `to`. */
enum anim_error anim_start(struct anim_track *track,
		const struct anim_state *from,
		const struct anim_state *to,
		uint64_t start_ns,
		uint64_t duration_ns,
		enum anim_curve curve);

/* Retarget an idle, finished, cancelled, or active track to a new target.
 * If active, samples at `now_ns` first so position is C0-continuous (and
 * velocity is carried into ANIM_CURVE_HERMITE). */
enum anim_error anim_retarget(struct anim_track *track,
		const struct anim_state *target,
		uint64_t now_ns,
		uint64_t duration_ns,
		enum anim_curve curve);

/* Sample the track at monotonic timestamp `now_ns`.
 * Writes the quantized visual state to `out` (if non-NULL).
 * Returns ANIM_OK on success, or a negative anim_error on invalid input or
 * backward timestamp. */
enum anim_error anim_sample(struct anim_track *track,
		uint64_t now_ns,
		struct anim_state *out);

/* Cancel an animation deterministically according to `mode`.
 * Always leaves the track inactive (anim_is_active() == 0) with zero velocity. */
enum anim_error anim_cancel(struct anim_track *track,
		enum anim_cancel_mode mode,
		uint64_t now_ns,
		struct anim_state *out);

/* Returns 1 if the track still needs future frames, 0 otherwise. */
int anim_is_active(const struct anim_track *track);

#endif /* DWL_PROTOTYPE_ANIM_H */
