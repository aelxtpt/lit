# feat: allow gui ssh target selection

Commit anchor: `31d6282`
Date: 2026-07-18

## Context

OIT now has an SSH snapshot target backend, but the GUI workers still created
local targets directly. That meant `oit-gui` could not attach to a remote Linux
host even though the backend path existed.

## Problem

The GUI needed target selection to flow through the same backend factory used by
the CLI. Without that, process actions and details could accidentally keep using
the local macOS backend while the snapshot path was intended to be remote.

## Change

Added `GuiTargetConfig` and parser support for `oit-gui --ssh HOST`,
`--target ssh://HOST`, and `--remote-oitctl PATH`. GUI snapshot, details, and
action workers now receive a shared `TargetBackendFactory` instead of calling
`create_local_target_backend()` internally. `GuiApp` stores the target config,
passes it into `GuiState`, and the top bar shows the selected target. README now
documents `oit-gui --target ssh://...`.

## Why this approach

Passing an explicit factory keeps target ownership inside each worker thread
while preserving the existing lifecycle. It also keeps local and remote behavior
behind the virtual `TargetBackend` interface and avoids global mutable target
state.

## Alternatives considered

One option was to add an in-app connection modal first. That would be a better
future UX, but command-line target selection is smaller and enough to verify the
backend path. Another option was to make only the snapshot worker remote, but
that would leave action workers pointed at the Mac host, which is dangerous.

## Technical debt avoided or accepted

Avoided debt: GUI workers no longer hardcode local backend creation. Accepted
debt: SSH GUI targets currently monitor snapshots; details and actions return
the backend's unsupported results until remote command protocols are added.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -DOIT_PLATFORM_MACOS=1 -c src/gui/GuiWorkers.cpp -o /tmp/oit-gui-workers.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -DOIT_PLATFORM_MACOS=1 -c src/gui/GuiActionWorkers.cpp -o /tmp/oit-gui-action-workers.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -DOIT_PLATFORM_MACOS=1 -c src/gui/main_gui.cpp -o /tmp/oit-main-gui.o`
- `git diff --check`
- source line count check for `src` and `tests`

`GuiApp.cpp` itself was not compiled in this checkout because the GUI target is
disabled by missing SDL3/Vulkan/Dear ImGui/ImPlot dependencies.

## Rollback notes

Revert this commit to make `oit-gui` local-target-only again and remove the GUI
target argument parser.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `src/gui/GuiActionWorkers.*`
- `src/gui/GuiApp.*`
- `src/gui/GuiTarget.*`
- `src/gui/GuiWorkers.*`
- `src/gui/main_gui.cpp`
- `src/gui/sections/GuiStateProcesses.inc`
- `tests/unit/test_gui_target.cpp`
- `tests/unit/test_main.cpp`
