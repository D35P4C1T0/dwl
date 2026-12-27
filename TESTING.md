# Testing the fork

## Baseline

Port commit `5762028` targets wlroots 0.21.0-dev at `9c05a3a16c4d7fcd96845a0d396320e13e1f2c77`. See [README.md](README.md) for private prefix setup. The system wlroots 0.20 package alone cannot build this tree.

Confirmed locally from a clean Git export at `41d2bf5` on CachyOS. Both builds completed and linked libwlroots-0.21.so from the private prefix. The XWayland build also linked libxcb-icccm. Earlier manual nested testing of the port mapped Foot, checked idle inhibitor destruction and exited cleanly. Actual X11 client coverage, headless automation on the port, sanitizer coverage, physical display behavior, and MangoWM benchmarks are pending.

## Clean build check

Run in Bash at repository root. This tests committed HEAD only. Test uncommitted changes separately in the worker's own checkout. The default local build may reuse a customized config.h. A clean export tests the shipped defaults.

```bash
(
  set -eu
  tmp=$(mktemp -d)
  trap 'rm -rf "$tmp"' EXIT
  git archive HEAD | tar -x -C "$tmp"
  cd "$tmp"
  make -j4
  ldd ./dwl | grep libwlroots-0.21
  make clean
  make -j4 XWAYLAND=-DXWAYLAND XLIBS='xcb xcb-icccm'
  ldd ./dwl | grep libwlroots-0.21
)
```

Clean between variants. Make does not automatically rebuild when only command-line flags change. The version flag can print a version and exit nonzero, so use a client lifecycle to establish readiness.

## Test boundaries

- A0 and B0 run their own standalone tests. Report compiler, flags, expected results and exact commands. Test both successful and invalid inputs. Use deterministic inputs and no compositor dependency.
- C0 provides the first repeatable headless test. Until integrated, there is no `make check` target. Document any missing client, protocol, or renderer dependency and retain useful errors.
- For headless tests create a unique mode-0700 runtime directory, unset inherited Wayland/X11 display and socket variables, and set `WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1`. Connect test clients only to the new socket.
- For nested tests resolve the parent Wayland socket to an absolute path **before** changing the runtime directory. Give only the compositor that parent path and `WLR_BACKENDS=wayland WLR_WL_OUTPUTS=1`. Clients must use the child socket. Do not rely on fixed socket numbers in a shared runtime directory.
- Capture output, bound startup and shutdown, and clean up owned processes after failure or interruption. A watchdog killing the compositor is a failure for a clean-shutdown test. No global process matching.
- For XWayland runtime verification use the DISPLAY assigned by the nested compositor, never the host value. Record X11 map and unmap evidence. Physical DRM, VRR, latency and suspend tests require a dedicated session.

## Evidence

Include commands, commit, configuration, result, relevant logs, skipped checks and reasons. Use [PLAN.md](PLAN.md) for the comparison protocol. Never report a benchmark or integration pass from a prototype alone.
