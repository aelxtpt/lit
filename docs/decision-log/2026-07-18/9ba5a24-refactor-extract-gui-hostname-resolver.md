# refactor: extract gui hostname resolver

Commit anchor: `9ba5a24`
Date: 2026-07-18

## Context

`GuiApp.cpp` still contained the reverse DNS helper and the asynchronous
hostname resolver worker used by the Connections tab.

## Problem

The resolver is not view rendering code, and keeping POSIX DNS includes and
worker lifecycle inside the main GUI file made the monolith harder to split. It
also obscured that hostname resolution is platform-neutral enough to live outside
the main UI surface.

## Change

`is_wildcard_address`, `reverse_lookup_address`, and `HostnameResolver` moved to
`src/gui/GuiHostnameResolver.*`. `GuiApp.cpp` now includes the resolver header
and keeps only the connection rendering/request flow. The test target compiles
the resolver and adds unit coverage for wildcard detection and invalid/wildcard
reverse lookup behavior.

## Why this approach

The resolver has a compact public API and no dependency on SDL, ImGui, or target
backends, so extracting it is a low-risk step toward smaller GUI files.

## Alternatives considered

One option was to move the entire Connections tab at once. That would have mixed
rendering changes with worker extraction. Moving the resolver first reduces the
main file and prepares a cleaner later split of connection rendering.

## Technical debt avoided or accepted

Avoided debt: `GuiApp.cpp` no longer owns POSIX reverse DNS setup or resolver
thread state. Accepted debt: the Connections tab rendering and selection state
still live in `GuiApp.cpp`, which remains oversized at roughly 7.0k lines.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/gui/GuiHostnameResolver.cpp -o /tmp/oit-gui-hostname-resolver.o`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`

The GUI binary itself was still not built in this local checkout because
SDL3/Vulkan/submodule GUI dependencies are not available.

## Rollback notes

Revert this commit to put the reverse DNS helper and resolver worker back into
`GuiApp.cpp`.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiApp.cpp`
- `src/gui/GuiHostnameResolver.hpp`
- `src/gui/GuiHostnameResolver.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_gui_hostname_resolver.cpp`
