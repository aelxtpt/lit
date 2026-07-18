# refactor: move disk actions into target backend

Commit anchor: `619ffb5`
Date: 2026-07-18

## Context

After the GUI worker extraction, disk action execution was still implemented
inside `GuiApp.cpp`. Those actions used Linux-specific commands and privileged
paths such as `fstrim`, `pkexec`, and `/proc/sys/vm/drop_caches`.

## Problem

The GUI should not know how each target operating system performs low-level disk
maintenance. Keeping Linux disk execution in the view layer would block macOS GUI
support and would make remote target support harder because the action could only
run on the local GUI host.

## Change

`DiskActionWorker` moved into `GuiActionWorkers.*` with the other target action
workers. It now maps GUI disk actions to `TargetDiskAction` and calls
`TargetBackend::run_disk_action`. Linux disk execution moved into the new
`src/platform/linux/DiskActions.*` module, and `LocalLinuxBackend` now reports
`disk_actions` support and delegates the virtual disk action call to that module.
Unsupported targets keep the base `TargetBackend` behavior.

## Why this approach

This keeps the user-facing GUI action flow unchanged while moving the OS-specific
behavior to `src/platform/linux`. The target backend is now the single place that
decides whether disk actions are available, which matches the multi-OS and future
remote-target direction.

## Alternatives considered

One option was to leave disk actions in `GuiApp.cpp` until the full GUI split.
That would have preserved a Linux shell-command island in the view layer. Another
option was to fold the commands into `LinuxBackend.cpp`; a dedicated Linux module
keeps the backend adapter smaller and makes the privileged command behavior
easier to audit separately.

## Technical debt avoided or accepted

Avoided debt: the GUI no longer executes `sync`, `fstrim`, or `drop_caches`
directly. Accepted debt: `GuiApp.cpp` still owns the filesystem usage scanner,
hostname resolver, and a few Linux helper calls for text parsing and service
detail display. macOS disk actions remain unsupported until there is a Darwin
equivalent that is safe and useful.

## Validation

- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/gui/GuiActionWorkers.cpp -o /tmp/oit-gui-action-workers.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/DiskActions.cpp -o /tmp/oit-linux-disk-actions.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/LinuxBackend.cpp -o /tmp/oit-linux-backend.o`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`

The CMake `format` target was not available, and `clang-format` is not installed
on this macOS host.

## Rollback notes

Revert this commit to restore disk action execution inside `GuiApp.cpp`. The
previous GUI worker extraction and CLI multi-OS backend remain independent.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiActionWorkers.hpp`
- `src/gui/GuiActionWorkers.cpp`
- `src/gui/GuiApp.cpp`
- `src/platform/linux/DiskActions.hpp`
- `src/platform/linux/DiskActions.cpp`
- `src/platform/linux/LinuxBackend.hpp`
- `src/platform/linux/LinuxBackend.cpp`
