# feat: allow gui target on macos

Commit anchor: `d37bbe9`
Date: 2026-07-18

## Context

The local macOS backend and GUI worker paths had moved behind `TargetBackend`,
but CMake still refused to create `oit-gui` outside Linux. The GUI startup code
also assumed Linux Polkit and `/proc/self/exe`.

## Problem

macOS support needs the target OS and the application surfaces to be buildable on
Darwin when the required GUI dependencies are available. Keeping an explicit
Linux-only GUI gate made macOS GUI parity impossible even after the backend split.

## Change

CMake now treats Linux and macOS as GUI-capable platforms, provided SDL3, Vulkan,
Dear ImGui, and ImPlot are discoverable. Dependency discovery accepts either
pkg-config targets or CMake package targets for SDL3 and Vulkan, which is more
natural on macOS with a Vulkan SDK or MoltenVK setup. The GUI now resolves the
current executable with `_NSGetExecutablePath` on macOS, and the Polkit
`pkexec` relaunch path is compiled only for Linux. README requirements and run
notes now describe GUI builds generically and call out macOS dependency
expectations.

## Why this approach

This keeps the existing Vulkan/SDL renderer and Linux packaging intact while
removing the artificial platform gate. macOS can now build the same GUI target
when the renderer dependencies and vendored submodules are present, while Linux
keeps its privileged relaunch behavior.

## Alternatives considered

One option was to add a separate macOS renderer path first. That would be larger
than necessary because the current SDL/Vulkan layer already contains portability
extension handling. Another option was to keep macOS CLI-only until dependencies
are vendored locally, but that would hide real GUI portability work behind
environment setup.

## Technical debt avoided or accepted

Avoided debt: GUI platform support is no longer hardcoded to Linux, and Polkit is
not invoked on macOS. Accepted debt: this checkout still cannot build `oit-gui`
because the `third_party/imgui` and `third_party/implot` submodules are empty and
the local macOS GUI dependencies are not complete. The GUI file remains oversized.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -DOIT_PLATFORM_MACOS=1 -c src/gui/GuiWorkers.cpp -o /tmp/oit-gui-workers.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -DOIT_PLATFORM_MACOS=1 -c src/gui/GuiActionWorkers.cpp -o /tmp/oit-gui-action-workers.o`
- `cmake --build build-macos --target help`
- `git diff --check`

`cmake --build build-macos --target help` did not list `oit-gui` in this local
checkout because the required GUI dependencies/submodules are missing.

## Rollback notes

Revert this commit to return the GUI CMake target to Linux-only and to restore
the previous Linux-only executable path and Polkit assumptions.

## Files touched

- `CMakeLists.txt`
- `cmake/Dependencies.cmake`
- `src/gui/GuiApp.cpp`
- `README.md`
