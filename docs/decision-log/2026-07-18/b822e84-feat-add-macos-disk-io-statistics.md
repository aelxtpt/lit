# feat: add macos disk io statistics

Commit anchor: `b822e84`
Date: 2026-07-18

## Context

OIT's macOS performance snapshot already listed mounts and created disk placeholders from mount sources. Linux, however, reports real block-device counters through `/proc/diskstats` and sysfs metadata.

## Problem

The macOS disk list did not include real read/write operation counters, byte counters, timing, or physical disk sizes from the storage stack. It also mixed pseudo mount sources into disk samples.

## Change

Added a `MacDiskProvider` that reads `IOBlockStorageDriver` statistics and child `IOMedia` metadata through IOKit. The macOS backend now uses IOKit disk samples first and appends `/dev/...` mount-based partition fallbacks when no disk sample already exists. Unit tests cover IOKit property mapping, anonymous disk rejection, mount fallback merging, pseudo mount filtering, and a live IOKit disk smoke.

## Why this approach

IOKit is the native public source for macOS block-storage driver statistics and matches the existing macOS GPU/sensor provider style. Keeping the logic in `MacDisk.*` removes disk-specific code from `MacBackend` and keeps platform responsibilities isolated.

## Alternatives considered

Keeping mount-derived placeholders would be simpler but preserves a known parity gap. Shelling out to `diskutil` or `iostat` would add text parsing and process execution; the provider can get the needed counters directly from IOKit.

## Technical debt avoided or accepted

The change avoids pseudo-filesystem disk rows by limiting mount fallbacks to `/dev/...` sources. It accepts that per-partition I/O counters are still fallback-only when IOKit exposes counters at the physical block-storage driver level.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --processes 0 --no-services --no-startup --no-connections | rg "CPUs|disks|GPUs|sensors"`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 1 --no-services --no-startup --no-connections | rg "^DISK" | head -5`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to return macOS disk samples to mount-derived placeholders inside `MacBackend`. The disk action provider and mount collection are independent.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacDisk.cpp`
- `src/platform/macos/MacDisk.hpp`
- `tests/unit/test_mac_disk.cpp`
- `tests/unit/test_main.cpp`
