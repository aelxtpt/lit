# refactor: route gui workers through target backend

Commit anchor: `ff90534`
Date: 2026-07-18

## Context

The GUI still carried Linux concrete collection and action workers inside
`GuiApp.cpp`. That kept the UI coupled to `LinuxSampler`, procfs, systemd, and
desktop-entry helpers even after the CLI moved onto the new multi-OS target
backend.

## Problem

Adding macOS support to the graphical app needs the UI to ask for target
capabilities and operations through one virtual backend contract. Leaving
snapshot, details, process, service, and startup workers inside the monolithic
GUI file would have encouraged more Linux-specific branches and made the file
harder to split safely.

## Change

Snapshot and details workers moved to `src/gui/GuiWorkers.*`, and process,
service, service-override, and startup action workers moved to
`src/gui/GuiActionWorkers.*`. The worker implementations now create the local
`TargetBackend` and call its virtual sampling, details, and action APIs instead
of instantiating Linux providers directly. The GUI keeps its existing request and
status types so the view code can continue to use the same labels and event-log
flow.

## Why this approach

This keeps the first GUI extraction mechanical and behavior-preserving while
putting the execution path behind the OS target abstraction. It also gives the
next macOS GUI pass smaller, testable units to compile without pulling the full
SDL/ImGui surface into every change.

## Alternatives considered

One option was to move directly to a full GUI module split. That would have made
this backend migration harder to review. Another option was to keep the workers
in `GuiApp.cpp` and only replace their internals; that would have helped macOS
support less because the oversized file would still be the only place to reason
about worker lifecycle and target operations.

## Technical debt avoided or accepted

Avoided debt: the main snapshot, process-details, service-details, process
action, service action, service override, and startup action paths no longer
depend on Linux concrete providers. Accepted debt: disk actions, disk usage,
hostname resolution helpers, and some Linux helper parsing remain in
`GuiApp.cpp`; the GUI target is still generated only for Linux in this checkout,
and `GuiApp.cpp` is still oversized after this first extraction.

## Validation

- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/gui/GuiWorkers.cpp -o /tmp/oit-gui-workers.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/gui/GuiActionWorkers.cpp -o /tmp/oit-gui-action-workers.o`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`

The CMake `format` target was not available, and `clang-format` is not installed
on this macOS host.

## Rollback notes

Revert this commit to return the GUI worker implementations to `GuiApp.cpp` and
to the previous Linux concrete providers. The CLI multi-OS backend from the prior
commit remains independent of this extraction.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiApp.cpp`
- `src/gui/GuiWorkers.hpp`
- `src/gui/GuiWorkers.cpp`
- `src/gui/GuiActionWorkers.hpp`
- `src/gui/GuiActionWorkers.cpp`
