# feat: introduce OIT multi-os target backend

Commit anchor: `2ce0898`
Date: 2026-07-18

## Context

The project needed to become OIT, an OS Internals Toolkit with Linux and macOS
as target operating systems. The existing collection path was hardwired through
`core/Sampler` and Linux providers, so even the console app could not build as a
native macOS target.

## Problem

Linux-specific sampling, actions, package metadata, executable names, and public
branding were mixed into common app code. Adding macOS by sprinkling `#ifdef`
checks into the app would have made the code harder to evolve and would not
match the requested virtual-function backend shape.

## Change

The build now produces `oit_core` and `oitctl`, with common sources separated
from platform sources in CMake. A new `TargetBackend` virtual interface defines
target identity, capabilities, sampling, details, and action contracts.
The previous sampler moved to `platform/linux/LinuxSampler`, and
`LocalLinuxBackend` wraps the existing Linux providers. `LocalMacBackend` adds a
Darwin implementation for local process, performance, launchd/startup, mount,
network-interface, socket, process-details, signal, process-tree/group, and
priority behavior. Public project branding, config paths, packaging metadata,
icons, docs, and CLI text were renamed from LIT to OIT.

## Why this approach

The backend interface keeps OS-specific code in `src/platform/<os>` while the
app and console renderer consume shared model types. This preserves the current
Linux behavior path but creates a clean place for macOS parity work without
forcing Linux abstractions such as `/proc`, systemd, cgroups, or eBPF onto
Darwin.

## Alternatives considered

One option was to keep `Sampler` generic and add macOS branches inside it. That
would have made the central sampler depend on two unrelated OS APIs. Another
option was to implement macOS by shelling out to `ps`, `netstat`, and
`launchctl`; shell fallbacks are used only where necessary because structured
Darwin APIs are safer for process and socket inventory.

## Technical debt avoided or accepted

Avoided debt: the CLI no longer depends on Linux concrete providers, and the
Linux implementation is isolated behind a virtual backend. Accepted debt: the
existing GUI is still Linux-concrete and oversized; CMake keeps the GUI Linux-only
until its workers and action paths move to `TargetBackend`. macOS service actions,
startup plist editing, sensors, GPU telemetry, and packaging remain future work.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `./build-macos/oitctl --help`
- `git diff --check`

The CMake `format-check` target was not available in the macOS build directory.
Linux build validation was not run from this macOS host.

## Rollback notes

Revert this commit to restore the Linux-only LIT build and original executable
names. If only the macOS backend causes trouble, remove `src/platform/macos` from
the platform source list and let `TargetFactory` fall back to the unsupported
backend while keeping the OIT rename.

## Files touched

- `CMakeLists.txt`
- `src/target/TargetBackend.hpp`
- `src/target/TargetFactory.cpp`
- `src/platform/linux/LinuxBackend.cpp`
- `src/platform/linux/LinuxSampler.cpp`
- `src/platform/macos/MacBackend.cpp`
- `src/app/App.cpp`
- `src/gui/GuiApp.cpp`
- `packaging/io.github.aelxtpt.oit.metainfo.xml`
- `README.md`
