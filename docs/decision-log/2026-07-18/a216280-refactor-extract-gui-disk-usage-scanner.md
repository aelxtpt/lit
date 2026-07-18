# refactor: extract gui disk usage scanner

Commit anchor: `a216280`
Date: 2026-07-18

## Context

`GuiApp.cpp` was still far above the project organization target and contained a
complete filesystem usage scanner plus its worker lifecycle. That code did not
depend on ImGui rendering and could be isolated safely.

## Problem

Keeping disk usage scanning inside the main GUI file made the file harder to
split and review. It also mixed a reusable background worker with view rendering
code, which works against the multi-platform cleanup goal.

## Change

Disk usage data structures, the recursive scanner, and `DiskUsageWorker` moved
to `src/gui/GuiDiskUsage.*`. `GuiApp.cpp` now includes that header and keeps only
the disk usage rendering methods. The test target compiles the new module, and a
new unit test verifies successful scans and missing-path failures.

## Why this approach

The scanner was a closed unit with a clear API and no SDL/ImGui dependency, so it
was a low-risk extraction that immediately reduces the GUI monolith while adding
direct coverage around the moved behavior.

## Alternatives considered

One option was to move the entire Disks tab at once. That would have produced a
larger diff because the tab rendering touches filters, selected rows, history,
and shared UI helpers. Extracting the scanner first keeps this commit mechanical
and prepares for a later Disks-tab split.

## Technical debt avoided or accepted

Avoided debt: background disk usage scanning is no longer embedded in
`GuiApp.cpp`. Accepted debt: `GuiApp.cpp` is still oversized at roughly 7.2k
lines, and the rendering code for the Disks tab remains there.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/gui/GuiDiskUsage.cpp -o /tmp/oit-gui-disk-usage.o`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`

The GUI binary itself was still not built in this local checkout because
SDL3/Vulkan/submodule GUI dependencies are not available.

## Rollback notes

Revert this commit to put disk usage structures, scanning, and worker lifecycle
back into `GuiApp.cpp`. The move is isolated from target backend behavior.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiApp.cpp`
- `src/gui/GuiDiskUsage.hpp`
- `src/gui/GuiDiskUsage.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_gui_disk_usage.cpp`
