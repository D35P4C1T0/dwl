/*
 * Bounded per-output presentation statistics accumulator (Task B1).
 */
#include "pacing.h"

#include <stdlib.h>
#include <string.h>

#define NS_PER_SEC UINT64_C(1000000000)

static int
cmp_u64(const void *a, const void *b)
{
	uint64_t va = *(const uint64_t *)a;
	uint64_t vb = *(const uint64_t *)b;

	if (va < vb)
		return -1;
	if (va > vb)
		return 1;
	return 0;
}

static uint64_t
percentile_sorted(const uint64_t *sorted, size_t count, unsigned int pct)
{
	size_t rank;

	if (count == 0)
		return 0;
	rank = ((size_t)pct * count + 99u) / 100u;
	if (rank == 0)
		return sorted[0];
	if (rank > count)
		return sorted[count - 1];
	return sorted[rank - 1];
}

void
render_pacing_init(struct render_pacing *p)
{
	if (!p)
		return;
	memset(p, 0, sizeof(*p));
}

void
render_pacing_reset(struct render_pacing *p)
{
	render_pacing_init(p);
}

bool
render_pacing_timespec_to_ns(int64_t sec, int64_t nsec, uint64_t *out_ns)
{
	uint64_t usec;
	uint64_t unsec;

	if (!out_ns || sec < 0 || nsec < 0 || nsec >= (int64_t)NS_PER_SEC)
		return false;

	usec = (uint64_t)sec;
	unsec = (uint64_t)nsec;
	if (usec > (UINT64_MAX - unsec) / NS_PER_SEC)
		return false;

	*out_ns = usec * NS_PER_SEC + unsec;
	return true;
}

enum render_pacing_result
render_pacing_record(struct render_pacing *p, uint64_t when_ns,
		bool presented, uint64_t refresh_ns)
{
	uint64_t delta_ns;

	if (!p)
		return RENDER_PACING_ERR_INVALID;

	if (!presented) {
		p->discarded_count++;
		return RENDER_PACING_DISCARDED;
	}

	if (p->has_last_present) {
		if (when_ns <= p->last_present_ns) {
			p->non_monotonic_count++;
			return RENDER_PACING_NON_MONOTONIC;
		}
		delta_ns = when_ns - p->last_present_ns;
		p->intervals[p->head] = delta_ns;
		p->head = (p->head + 1u) % RENDER_PACING_WINDOW;
		if (p->window_count < RENDER_PACING_WINDOW)
			p->window_count++;
		p->interval_count++;

		/* Count intervals exceeding 1.5x the prior predicted refresh without
		 * overflowing uint64_t; unknown refresh (0) never fabricates misses. */
		if (p->last_refresh_ns > 0 && delta_ns > p->last_refresh_ns
				&& (delta_ns - p->last_refresh_ns) > (p->last_refresh_ns / 2u))
			p->over_refresh_count++;
	}

	p->presented_count++;
	p->last_present_ns = when_ns;
	p->last_refresh_ns = refresh_ns;
	p->has_last_present = true;
	return RENDER_PACING_OK;
}

bool
render_pacing_stats(const struct render_pacing *p,
		struct render_pacing_stats *out)
{
	uint64_t sorted[RENDER_PACING_WINDOW];
	size_t n;

	if (!p || !out)
		return false;

	memset(out, 0, sizeof(*out));
	n = p->window_count;
	out->window_capacity = RENDER_PACING_WINDOW;
	out->window_samples = n;
	out->presented_count = p->presented_count;
	out->discarded_count = p->discarded_count;
	out->interval_count = p->interval_count;
	out->non_monotonic_count = p->non_monotonic_count;
	out->over_refresh_count = p->over_refresh_count;
	out->last_refresh_ns = p->last_refresh_ns;

	if (n == 0)
		return true;

	memcpy(sorted, p->intervals, n * sizeof(sorted[0]));
	qsort(sorted, n, sizeof(sorted[0]), cmp_u64);

	out->min_ns = sorted[0];
	out->p50_ns = percentile_sorted(sorted, n, 50u);
	out->p95_ns = percentile_sorted(sorted, n, 95u);
	out->p99_ns = percentile_sorted(sorted, n, 99u);
	out->max_ns = sorted[n - 1];
	return true;
}
