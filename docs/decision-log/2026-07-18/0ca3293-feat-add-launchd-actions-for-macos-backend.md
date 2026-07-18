# feat: add launchd actions for macos backend

Commit anchor: `0ca3293`
Date: 2026-07-18

## Context

The macOS backend could inventory processes, performance data, launchd plists,
and sockets, but service and startup actions still stopped at the generic
`TargetBackend` fallback. The GUI action workers had already been routed through
the target abstraction, so the missing piece was a Darwin-specific action layer.

## Problem

macOS parity needs launchd operations exposed through the same service/startup
contracts used by Linux systemd and desktop autostart. Shell-string launchctl
wrappers would be risky because service labels and plist paths can cross UI and
CLI boundaries.

## Change

Added `MacLaunchd`, a small macOS-specific helper that validates launchd labels,
maps OIT scopes to launchd domains, derives plist labels, builds argv-based
`launchctl` commands, and executes those commands without a shell. The local
macOS backend now advertises service and startup actions, delegates
start/stop/restart/reload/enable/disable to launchd, and uses the same domain
mapping when reading details. The startup UI now enables its toggle button for
`launchd-plist` entries, while plist editing remains blocked with an explicit
message until it can be implemented with structured plist parsing/writing.

## Why this approach

Keeping launchd behavior in its own helper prevents Darwin command semantics
from leaking into the generic backend or GUI. Building commands as argv vectors
also lets unit tests assert the exact launchctl calls without mutating the host
services during tests.

## Alternatives considered

One option was to run launchctl through existing shell-command helpers. That was
smaller, but would make label escaping harder to reason about. Another option
was to model launchd as a full provider like the Linux systemd provider before
exposing any action. That remains a useful future cleanup, but the focused helper
unblocks safe parity sooner.

## Technical debt avoided or accepted

Avoided debt: launchd command construction is tested without shell interpolation,
and LaunchAgents now map to the current GUI domain instead of being treated as
system daemons. Accepted debt: launchd disabled-state discovery is still basic,
and plist content editing remains unsupported until OIT can parse and write plist
files safely.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --processes 3`
- `./build-macos/oit-tests`
- `git diff --check`
- source line count check for `src` and `tests`

`cmake --build build-macos --target format` could not run because the local
CMake configuration did not create a `format` target; `clang-format` is not
installed in this environment.

## Rollback notes

Revert this commit to return macOS services and startup entries to inventory-only
behavior and to disable launchd plist toggles in the GUI.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/gui/GuiActionWorkers.*`
- `src/gui/sections/GuiStateModals.inc`
- `src/gui/sections/GuiStateServicesStartup.inc`
- `src/platform/macos/MacBackend.*`
- `src/platform/macos/MacLaunchd.*`
- `tests/unit/test_mac_launchd.cpp`
- `tests/unit/test_main.cpp`
