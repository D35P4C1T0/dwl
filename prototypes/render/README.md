# Animation timing & interpolation prototype (Task B0)

Standalone C99 interpolation prototype with no wlroots, Wayland, or GPU dependencies. All timestamps are caller-supplied monotonic nanoseconds (`uint64_t`), making every test run deterministic.

## One-command tests

Standard strict-warning run:

```sh
make -C prototypes/render test
```

AddressSanitizer + UndefinedBehaviorSanitizer run:

```sh
make -C prototypes/render test-sanitizers
```

Clean generated test binaries before committing:

```sh
make -C prototypes/render clean
```

## What this tests vs. what it does NOT test

- **Verified here (deterministic math):** start/midpoint/end evaluation across linear, cubic ease-out, cubic ease-in-out, and cubic Hermite curves; zero-duration and no-op immediate settlement; interrupted motion with exact C0 position continuity (and C1 velocity continuity for Hermite); skipped frames and `UINT64_MAX` timestamp wrap safety; all three cancellation modes (snap to target, stop at current, snap to start); and invalid input rejection (NULL pointers, negative dimensions, out-of-range/NaN/Inf opacity, invalid enums, excessive duration, backward timestamps, and `INT32_MIN..INT32_MAX` spans).
- **Not verified here (runtime frame performance):** actual compositor frame pacing, GPU submission time, `wlr_scene_timer` / `wlr_output_event_present` latency, missed refreshes under real clients, or direct scanout behavior. Those require live compositor integration and hardware/nested benchmarks per `PLAN.md` and `docs/design/rendering.md`.
