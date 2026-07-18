# refactor: split gui state render sections

Commit anchor: `f03fca4`
Date: 2026-07-18

## Context

The objective explicitly calls out that the code should not have files over
3,000 lines. After extracting workers and helpers, `GuiApp.cpp` was still around
7,000 lines because it contained every `GuiState` rendering method.

## Problem

The GUI render code was too large to navigate and contradicted the project
organization requirement. Moving the full `GuiState` class to separately
compiled files requires a larger header/API split, and this checkout cannot
currently compile the GUI target because the SDL/Vulkan/submodule dependencies
are unavailable.

## Change

`GuiState` rendering methods were grouped into section include files under
`src/gui/sections`: modals, processes/performance, disks, services/startup, and
connections/information/settings. `GuiApp.cpp` now keeps startup, shared state,
selection, requests, lifecycle, and includes those section files. All C++,
header, and section files in `src` and `tests` are now below 3,000 lines.

## Why this approach

This is a mechanical split that preserves the same translation unit and avoids a
risky symbol-visibility refactor while the GUI cannot be fully built locally. It
turns the monolith into navigable UI areas immediately and sets up a future
conversion from section includes to separately compiled `GuiState` modules once
the class declaration and helper boundaries are formalized.

## Alternatives considered

One option was to move `GuiState` into a public header and split each section
into true `.cpp` files now. That is the cleaner end state, but it would be hard
to validate without the GUI dependencies in this checkout. Another option was to
leave the file oversized until the GUI can build; that would keep violating the
line-count requirement and slow further macOS parity work.

## Technical debt avoided or accepted

Avoided debt: no source/test file is currently above 3,000 lines, and the GUI
rendering code is grouped by responsibility. Accepted debt: the section files are
included into `GuiApp.cpp` rather than compiled as separate translation units.
The next cleanup should promote `GuiState` and shared UI helpers into formal
headers so sections can become regular `.cpp` files.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`
- `find src tests -type f \( -name '*.cpp' -o -name '*.hpp' -o -name '*.inc' \) -print0 | xargs -0 wc -l | sort -nr | head -20`

The line-count check showed `src/gui/GuiApp.cpp` as the largest source-like file
at 2,843 lines. The GUI binary itself was still not built in this checkout
because SDL3/Vulkan/submodule GUI dependencies are not available.

## Rollback notes

Revert this commit to inline the section methods back into `GuiApp.cpp`. The
split is intentionally textual and does not change runtime behavior.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiApp.cpp`
- `src/gui/sections/GuiStateModals.inc`
- `src/gui/sections/GuiStateProcesses.inc`
- `src/gui/sections/GuiStateDisks.inc`
- `src/gui/sections/GuiStateServicesStartup.inc`
- `src/gui/sections/GuiStateConnectionsInfoSettings.inc`
