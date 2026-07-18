# feat: add macos process memory maps

Commit anchor: `fc032d8`
Date: 2026-07-18

## Context

OIT's Linux process details include memory maps, and the GUI already has a memory-map tab. The macOS process details provider added thread data first, leaving the map tab empty on local macOS targets.

## Problem

macOS exposes process regions through `PROC_PIDREGIONPATHINFO`, but the backend did not translate those regions into the shared `MemoryMapInfo` model. That kept macOS process inspection shallower than the existing Linux path.

## Change

Extended `MacProcessDetailsProvider` with `read_maps`, mapping Darwin region address, size, protection bits, file offset, inode, and path into `MemoryMapInfo`. The macOS backend now populates `ProcessDetails::maps`, and unit tests cover permission mapping, region conversion, and a live current-process map read.

## Why this approach

Using `proc_pidinfo` keeps the implementation in the same public Darwin API family as the macOS thread reader. Iterating by each returned region end mirrors the kernel API and keeps the backend free of Mach task-port requirements.

## Alternatives considered

Using Mach VM APIs could expose deeper region metadata, but that requires task ports and broader permission handling. Parsing external tools such as `vmmap` would add process execution and brittle text parsing, so it was avoided.

## Technical debt avoided or accepted

The change avoids shelling out and avoids requiring elevated task access for the common case. It accepts a simple `rwx` permission string and does not yet expose share mode, max protection, or submap metadata.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to stop reading macOS memory maps and return the process details map tab to empty on local macOS targets. The thread provider from the previous commit remains independent.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacProcessDetails.cpp`
- `src/platform/macos/MacProcessDetails.hpp`
- `tests/unit/test_mac_process_details.cpp`
