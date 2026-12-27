/*
 * Standalone monotonic animation / interpolation prototype for dwl (Task B0).
 */
#include "anim.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define NS_PER_SEC 1000000000.0

static int
curve_is_valid(enum anim_curve curve)
{
	switch (curve) {
	case ANIM_CURVE_LINEAR:
	case ANIM_CURVE_EASE_OUT_CUBIC:
	case ANIM_CURVE_EASE_IN_OUT_CUBIC:
	case ANIM_CURVE_HERMITE:
		return 1;
	}
	return 0;
}

static struct anim_vec5
state_to_vec(const struct anim_state *s)
{
	struct anim_vec5 v;

	v.x = (double)s->box.x;
	v.y = (double)s->box.y;
	v.w = (double)s->box.width;
	v.h = (double)s->box.height;
	v.opacity = s->opacity;
	return v;
}

static int32_t
clamp_round_i32(double val, int32_t min_val, int32_t max_val)
{
	double rounded;

	if (!isfinite(val))
		return min_val;
	rounded = round(val);
	if (rounded <= (double)min_val)
		return min_val;
	if (rounded >= (double)max_val)
		return max_val;
	return (int32_t)rounded;
}

static double
clamp_unit(double val)
{
	if (!isfinite(val) || val <= 0.0)
		return 0.0;
	if (val >= 1.0)
		return 1.0;
	return val;
}

static struct anim_state
vec_to_state(const struct anim_vec5 *v)
{
	struct anim_state s;

	s.box.x = clamp_round_i32(v->x, INT32_MIN, INT32_MAX);
	s.box.y = clamp_round_i32(v->y, INT32_MIN, INT32_MAX);
	s.box.width = clamp_round_i32(v->w, 0, INT32_MAX);
	s.box.height = clamp_round_i32(v->h, 0, INT32_MAX);
	s.opacity = clamp_unit(v->opacity);
	return s;
}

static int
vec_equal_exact(const struct anim_vec5 *a, const struct anim_vec5 *b)
{
	return a->x == b->x && a->y == b->y && a->w == b->w
		&& a->h == b->h && a->opacity == b->opacity;
}

static void
vec_zero(struct anim_vec5 *v)
{
	v->x = 0.0;
	v->y = 0.0;
	v->w = 0.0;
	v->h = 0.0;
	v->opacity = 0.0;
}

/* Evaluate scalar position and derivative (in units per normalized u) for u in [0, 1]. */
static void
eval_channel(double p0, double p1, double m0, enum anim_curve curve, double u,
		double *out_val, double *out_du)
{
	double delta = p1 - p0;
	double inv;
	double e;
	double de;

	switch (curve) {
	case ANIM_CURVE_LINEAR:
		*out_val = p0 + delta * u;
		*out_du = delta;
		return;
	case ANIM_CURVE_EASE_OUT_CUBIC:
		inv = 1.0 - u;
		e = 1.0 - inv * inv * inv;
		de = 3.0 * inv * inv;
		*out_val = p0 + delta * e;
		*out_du = delta * de;
		return;
	case ANIM_CURVE_EASE_IN_OUT_CUBIC:
		if (u < 0.5) {
			e = 4.0 * u * u * u;
			de = 12.0 * u * u;
		} else {
			double f = -2.0 * u + 2.0;
			e = 1.0 - (f * f * f) / 2.0;
			de = 3.0 * f * f;
		}
		*out_val = p0 + delta * e;
		*out_du = delta * de;
		return;
	case ANIM_CURVE_HERMITE:
		/* Cubic Hermite spline with p'(0) = m0, p'(1) = 0.
		 * h00(u) = 2u^3 - 3u^2 + 1
		 * h10(u) = u^3 - 2u^2 + u
		 * h01(u) = -2u^3 + 3u^2
		 */
		{
			double u2 = u * u;
			double u3 = u2 * u;
			double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
			double h10 = u3 - 2.0 * u2 + u;
			double h01 = -2.0 * u3 + 3.0 * u2;
			double dh00 = 6.0 * u2 - 6.0 * u;
			double dh10 = 3.0 * u2 - 4.0 * u + 1.0;
			double dh01 = -6.0 * u2 + 6.0 * u;

			*out_val = h00 * p0 + h10 * m0 + h01 * p1;
			*out_du = dh00 * p0 + dh10 * m0 + dh01 * p1;
		}
		return;
	}
	*out_val = p1;
	*out_du = 0.0;
}

static void
eval_track_at_u(struct anim_track *track, double u, double dur_sec)
{
	double du_x, du_y, du_w, du_h, du_o;
	double m0_x = track->start_vel.x * dur_sec;
	double m0_y = track->start_vel.y * dur_sec;
	double m0_w = track->start_vel.w * dur_sec;
	double m0_h = track->start_vel.h * dur_sec;
	double m0_o = track->start_vel.opacity * dur_sec;

	eval_channel(track->from_v.x, track->to_v.x, m0_x, track->curve, u,
			&track->cur_v.x, &du_x);
	eval_channel(track->from_v.y, track->to_v.y, m0_y, track->curve, u,
			&track->cur_v.y, &du_y);
	eval_channel(track->from_v.w, track->to_v.w, m0_w, track->curve, u,
			&track->cur_v.w, &du_w);
	eval_channel(track->from_v.h, track->to_v.h, m0_h, track->curve, u,
			&track->cur_v.h, &du_h);
	eval_channel(track->from_v.opacity, track->to_v.opacity, m0_o, track->curve, u,
			&track->cur_v.opacity, &du_o);

	if (dur_sec > 0.0) {
		track->cur_vel.x = du_x / dur_sec;
		track->cur_vel.y = du_y / dur_sec;
		track->cur_vel.w = du_w / dur_sec;
		track->cur_vel.h = du_h / dur_sec;
		track->cur_vel.opacity = du_o / dur_sec;
	} else {
		vec_zero(&track->cur_vel);
	}
	track->current_state = vec_to_state(&track->cur_v);
}

enum anim_error
anim_validate_state(const struct anim_state *state)
{
	if (!state)
		return ANIM_ERR_INVALID_ARG;
	if (state->box.width < 0 || state->box.height < 0)
		return ANIM_ERR_INVALID_BOX;
	if (!isfinite(state->opacity) || state->opacity < 0.0 || state->opacity > 1.0)
		return ANIM_ERR_INVALID_OPACITY;
	return ANIM_OK;
}

enum anim_error
anim_init(struct anim_track *track, const struct anim_state *initial)
{
	enum anim_error err;

	if (!track)
		return ANIM_ERR_INVALID_ARG;
	err = anim_validate_state(initial);
	if (err != ANIM_OK)
		return err;

	memset(track, 0, sizeof(*track));
	track->status = ANIM_IDLE;
	track->curve = ANIM_CURVE_LINEAR;
	track->from_state = *initial;
	track->to_state = *initial;
	track->current_state = *initial;
	track->from_v = state_to_vec(initial);
	track->to_v = track->from_v;
	track->cur_v = track->from_v;
	vec_zero(&track->start_vel);
	vec_zero(&track->cur_vel);
	return ANIM_OK;
}

static enum anim_error
start_internal(struct anim_track *track,
		const struct anim_vec5 *from_v,
		const struct anim_state *from_state,
		const struct anim_state *to,
		const struct anim_vec5 *initial_vel,
		uint64_t start_ns,
		uint64_t duration_ns,
		enum anim_curve curve)
{
	struct anim_vec5 to_v;
	enum anim_error err;

	if (!track)
		return ANIM_ERR_INVALID_ARG;
	err = anim_validate_state(to);
	if (err != ANIM_OK)
		return err;
	if (!curve_is_valid(curve))
		return ANIM_ERR_INVALID_CURVE;
	if (duration_ns > ANIM_MAX_DURATION_NS)
		return ANIM_ERR_INVALID_DURATION;

	to_v = state_to_vec(to);

	track->curve = curve;
	track->start_ns = start_ns;
	track->duration_ns = duration_ns;
	track->last_sample_ns = start_ns;
	track->has_sampled = 1;
	track->from_state = *from_state;
	track->to_state = *to;
	track->from_v = *from_v;
	track->to_v = to_v;

	/* Zero duration or already at target (with zero velocity, or a curve that
	 * does not consume initial velocity): finish immediately so the compositor
	 * schedules zero animation frames. */
	if (duration_ns == 0 || (vec_equal_exact(from_v, &to_v)
			&& (curve != ANIM_CURVE_HERMITE || !initial_vel
			|| (initial_vel->x == 0.0 && initial_vel->y == 0.0
			&& initial_vel->w == 0.0 && initial_vel->h == 0.0
			&& initial_vel->opacity == 0.0)))) {
		track->status = ANIM_FINISHED;
		track->cur_v = to_v;
		track->current_state = *to;
		vec_zero(&track->start_vel);
		vec_zero(&track->cur_vel);
		return ANIM_OK;
	}

	if (initial_vel)
		track->start_vel = *initial_vel;
	else
		vec_zero(&track->start_vel);

	track->status = ANIM_ACTIVE;
	track->cur_v = *from_v;
	track->cur_vel = track->start_vel;
	track->current_state = vec_to_state(&track->cur_v);
	return ANIM_OK;
}

enum anim_error
anim_start(struct anim_track *track,
		const struct anim_state *from,
		const struct anim_state *to,
		uint64_t start_ns,
		uint64_t duration_ns,
		enum anim_curve curve)
{
	struct anim_vec5 from_v;
	enum anim_error err;

	err = anim_validate_state(from);
	if (err != ANIM_OK)
		return err;
	from_v = state_to_vec(from);
	return start_internal(track, &from_v, from, to, NULL,
			start_ns, duration_ns, curve);
}

enum anim_error
anim_retarget(struct anim_track *track,
		const struct anim_state *target,
		uint64_t now_ns,
		uint64_t duration_ns,
		enum anim_curve curve)
{
	struct anim_vec5 carry_pos;
	struct anim_vec5 carry_vel;
	struct anim_state carry_state;
	enum anim_error err;

	if (!track)
		return ANIM_ERR_INVALID_ARG;
	/* Validate target/curve/duration before mutating the active track so
	 * a rejected retarget leaves the running animation intact. */
	err = anim_validate_state(target);
	if (err != ANIM_OK)
		return err;
	if (!curve_is_valid(curve))
		return ANIM_ERR_INVALID_CURVE;
	if (duration_ns > ANIM_MAX_DURATION_NS)
		return ANIM_ERR_INVALID_DURATION;

	if (track->status == ANIM_ACTIVE) {
		err = anim_sample(track, now_ns, NULL);
		if (err != ANIM_OK)
			return err;
	} else if (track->has_sampled && now_ns < track->last_sample_ns) {
		return ANIM_ERR_TIME_BACKWARD;
	}

	carry_pos = track->cur_v;
	carry_vel = track->cur_vel;
	carry_state = track->current_state;

	return start_internal(track, &carry_pos, &carry_state, target,
			&carry_vel, now_ns, duration_ns, curve);
}

enum anim_error
anim_sample(struct anim_track *track,
		uint64_t now_ns,
		struct anim_state *out)
{
	uint64_t elapsed_ns;
	double u;
	double dur_sec;

	if (!track)
		return ANIM_ERR_INVALID_ARG;

	if (track->status != ANIM_ACTIVE) {
		if (out)
			*out = track->current_state;
		return ANIM_OK;
	}

	if (now_ns < track->start_ns || (track->has_sampled && now_ns < track->last_sample_ns))
		return ANIM_ERR_TIME_BACKWARD;

	track->last_sample_ns = now_ns;
	track->has_sampled = 1;

	/* Subtraction avoids uint64_t overflow near UINT64_MAX. */
	elapsed_ns = now_ns - track->start_ns;
	if (elapsed_ns >= track->duration_ns) {
		track->status = ANIM_FINISHED;
		track->cur_v = track->to_v;
		track->current_state = track->to_state;
		vec_zero(&track->cur_vel);
		if (out)
			*out = track->current_state;
		return ANIM_OK;
	}

	dur_sec = (double)track->duration_ns / NS_PER_SEC;
	u = (double)elapsed_ns / (double)track->duration_ns;
	eval_track_at_u(track, u, dur_sec);

	if (out)
		*out = track->current_state;
	return ANIM_OK;
}

enum anim_error
anim_cancel(struct anim_track *track,
		enum anim_cancel_mode mode,
		uint64_t now_ns,
		struct anim_state *out)
{
	enum anim_error err;

	if (!track)
		return ANIM_ERR_INVALID_ARG;

	switch (mode) {
	case ANIM_CANCEL_SNAP_TARGET:
		track->cur_v = track->to_v;
		track->current_state = track->to_state;
		break;
	case ANIM_CANCEL_STOP_AT_CURRENT:
		if (track->status == ANIM_ACTIVE) {
			err = anim_sample(track, now_ns, NULL);
			if (err != ANIM_OK)
				return err;
		}
		break;
	case ANIM_CANCEL_SNAP_START:
		track->cur_v = track->from_v;
		track->current_state = track->from_state;
		break;
	default:
		return ANIM_ERR_INVALID_ARG;
	}

	track->status = ANIM_CANCELLED;
	vec_zero(&track->start_vel);
	vec_zero(&track->cur_vel);

	if (out)
		*out = track->current_state;
	return ANIM_OK;
}

int
anim_is_active(const struct anim_track *track)
{
	return track && track->status == ANIM_ACTIVE;
}
