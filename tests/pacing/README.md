# Presentation Pacing Statistics (Task B1)

Standalone tests for `src/render/pacing.[ch]` (bounded 256-interval per-output presentation accumulator, nanoseconds, integer nearest-rank percentiles).

## Running Tests

```sh
make -C tests/pacing test
make -C tests/pacing test-sanitizers
make -C tests/pacing clean
```

## Lead Integration Example (Pinned wlroots 0.21.0-dev at `9c05a3a`)

Reference header: `<wlr/types/wlr_output.h>` (`struct wlr_output_event_present`: `presented`, `when`, `refresh` in nsec, `0` if unknown).

```c
#include "src/render/pacing.h"

/* In struct Monitor: */
struct wl_listener present;
struct render_pacing pacing;

/* Callback for wlr_output->events.present: */
static void
presentnotify(struct wl_listener *listener, void *data)
{
	Monitor *m = wl_container_of(listener, m, present);
	struct wlr_output_event_present *ev = data;
	uint64_t when_ns = 0;
	uint64_t refresh_ns = ev->refresh > 0 ? (uint64_t)ev->refresh : 0;

	if (ev->presented && !render_pacing_timespec_to_ns(
			ev->when.tv_sec, ev->when.tv_nsec, &when_ns))
		return;

	render_pacing_record(&m->pacing, when_ns, ev->presented, refresh_ns);
}

/* In createmon() alongside m->frame / m->destroy / m->request_state: */
render_pacing_init(&m->pacing);
LISTEN(&wlr_output->events.present, &m->present, presentnotify);

/* On output state/mode/enable changes (requestmonstate, powermgrsetmode,
 * outputmgrapplyortest after commit): */
render_pacing_reset(&m->pacing);

/* In cleanupmon() alongside wl_list_remove(&m->frame.link): */
wl_list_remove(&m->present.link);
```

No timers, heap allocations, or scene mutations are introduced. Query via `render_pacing_stats(&m->pacing, &stats)` when exposing diagnostics or benchmark metrics.
