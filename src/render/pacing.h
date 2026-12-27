/*
 * Bounded per-output presentation statistics accumulator (Task B1).
 *
 * Pure C, no wlroots includes, no allocations, no timers, no scene access.
 * All timestamps, refresh intervals, and percentile results use nanoseconds.
 *
 * Window semantics:
 * - Percentile and min/max statistics are computed over the most recent
 *   RENDER_PACING_WINDOW (256) valid frame-to-frame presentation intervals
 *   using the integer nearest-rank method:
 *     index = (percentile * count + 99) / 100 - 1  (for count > 0, p in 1..100).
 * - Cumulative counters (presented_count, discarded_count, interval_count,
 *   non_monotonic_count, over_refresh_count) span from init/reset.
 * - Call render_pacing_reset() whenever an output's mode, enable state, or
 *   adaptive-sync configuration changes.
 */
#ifndef DWL_RENDER_PACING_H
#define DWL_RENDER_PACING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RENDER_PACING_WINDOW 256

enum render_pacing_result {
	RENDER_PACING_OK = 0,
	RENDER_PACING_DISCARDED = 1,
	RENDER_PACING_NON_MONOTONIC = 2,
	RENDER_PACING_ERR_INVALID = -1,
};

struct render_pacing {
	uint64_t intervals[RENDER_PACING_WINDOW];
	size_t head;
	size_t window_count;

	uint64_t presented_count;
	uint64_t discarded_count;
	uint64_t interval_count;
	uint64_t non_monotonic_count;
	uint64_t over_refresh_count;

	uint64_t last_present_ns;
	uint64_t last_refresh_ns;
	bool has_last_present;
};

struct render_pacing_stats {
	size_t window_capacity;
	size_t window_samples;

	uint64_t presented_count;
	uint64_t discarded_count;
	uint64_t interval_count;
	uint64_t non_monotonic_count;
	uint64_t over_refresh_count;
	uint64_t last_refresh_ns;

	/* Nanoseconds across the active window (0 when window_samples == 0). */
	uint64_t min_ns;
	uint64_t p50_ns;
	uint64_t p95_ns;
	uint64_t p99_ns;
	uint64_t max_ns;
};

/* Initialize or clear a per-output accumulator (call on output creation and
 * on output mode/enable/VRR changes). */
void render_pacing_init(struct render_pacing *p);
void render_pacing_reset(struct render_pacing *p);

/* Convert a non-negative monotonic (sec, nsec) pair into nanoseconds without
 * signed or unsigned overflow. Returns false on negative values, nsec >= 1e9,
 * overflow, or NULL out_ns. */
bool render_pacing_timespec_to_ns(int64_t sec, int64_t nsec, uint64_t *out_ns);

/* Record one presentation event for an output.
 * - when_ns: monotonic presentation timestamp in nanoseconds (ignored when
 *   presented is false).
 * - presented: true if the frame was presented, false if discarded.
 * - refresh_ns: predicted next refresh interval in nanoseconds, or 0 if
 *   unknown (e.g. VRR or headless backend).
 *
 * Returns RENDER_PACING_OK for an accepted presented event,
 * RENDER_PACING_DISCARDED when presented is false,
 * RENDER_PACING_NON_MONOTONIC when a presented event has when_ns <= last_present_ns
 * (leaves last_present_ns and the interval ring unchanged),
 * or RENDER_PACING_ERR_INVALID if p is NULL. */
enum render_pacing_result render_pacing_record(struct render_pacing *p,
		uint64_t when_ns, bool presented, uint64_t refresh_ns);

/* Compute snapshot statistics for the accumulator. Returns false if p or out
 * is NULL. */
bool render_pacing_stats(const struct render_pacing *p,
		struct render_pacing_stats *out);

#endif /* DWL_RENDER_PACING_H */
