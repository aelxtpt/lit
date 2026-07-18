# refactor: move shared text helpers out of linux platform

Commit anchor: `973ad4e`
Date: 2026-07-18

## Context

`GuiApp.cpp` no longer used Linux concrete samplers or action providers, but it
still included `platform/linux/LinuxHelpers.hpp` for generic string parsing and
file-reading helpers.

## Problem

The GUI needs to become a cross-target surface. Depending on a Linux helper
header for `trim`, `split_ws`, numeric parsing, and text file reads kept a false
platform dependency in the UI and made macOS GUI support look more Linux-bound
than it really is.

## Change

Common helpers moved into `src/core/Text.hpp` and `src/core/FileIO.hpp`.
`LinuxHelpers.hpp` now reexports those generic helpers for existing Linux
providers while keeping Linux-only helpers such as symlink reads, command output,
and safe system identifiers. `GuiApp.cpp` now includes the common helper headers
directly.

## Why this approach

The change keeps existing Linux call sites stable and avoids a broad provider
rewrite. At the same time, the GUI is no longer coupled to `src/platform/linux`
for generic parsing behavior.

## Alternatives considered

One option was to rename `LinuxHelpers.hpp` and migrate every provider at once.
That would have created a broad mechanical diff unrelated to the GUI
portability boundary. Another option was to duplicate helpers in the GUI, which
would have made later parsing fixes more error-prone.

## Technical debt avoided or accepted

Avoided debt: generic helpers now live under `src/core`, and the GUI has no direct
Linux helper include. Accepted debt: platform providers still call the reexported
`linux_helpers` names until a separate cleanup is worth doing. `GuiApp.cpp`
remains oversized and still owns UI-specific disk usage scanning.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Sysfs.cpp -o /tmp/oit-linux-sysfs.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Procfs.cpp -o /tmp/oit-linux-procfs.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Startup.cpp -o /tmp/oit-linux-startup.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/DesktopEntries.cpp -o /tmp/oit-linux-desktop-entries.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Netlink.cpp -o /tmp/oit-linux-netlink.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Gpu.cpp -o /tmp/oit-linux-gpu.o`
- `c++ -I src -std=gnu++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Wold-style-cast -c src/platform/linux/Sensors.cpp -o /tmp/oit-linux-sensors.o`
- `git diff --check`
- `rg -n "#include \"platform/linux|linux_helpers" src/gui`

The direct `Netlink.cpp` compile emitted an existing signedness warning with the
chosen warning flags, but completed successfully. The CMake `format` target was
not available because `clang-format` is not installed on this macOS host.

## Rollback notes

Revert this commit to return generic helper implementations to
`platform/linux/LinuxHelpers.hpp` and restore the GUI's Linux helper include.

## Files touched

- `CMakeLists.txt`
- `src/core/FileIO.hpp`
- `src/core/Text.hpp`
- `src/gui/GuiApp.cpp`
- `src/platform/linux/LinuxHelpers.hpp`
