# feat: add menu bar telemetry model

Commit anchor: `f215baf`
Date: 2026-07-20

## Context

The macOS menu bar widgets need compact, stable metrics from the same local or
SSH snapshot stream already used by the main GUI.

## Problem

UI code had no reusable view model for short histories, top processes, or
network rates. Remote one-shot snapshots also report zero rate fields, and a
zero GPU value could mean either idle or unavailable telemetry.

## Change

Added opt-in menu bar preferences and a platform-neutral metrics tracker that
derives CPU, memory, GPU, process, and interface summaries over a two-minute
window. Remote process CPU and network rates are calculated from cumulative
counters. GPU samples now carry an availability flag; Linux reads
`gpu_busy_percent` when present, and the snapshot wire accepts both legacy and
extended GPU rows.

## Why this approach

Keeping calculations outside AppKit makes them deterministic and unit testable.
The tracker consumes existing `SystemSnapshot` values, so menu widgets do not
start a second local sampler or an additional SSH connection.

## Alternatives considered

Calculating rates inside Objective-C views would couple telemetry semantics to
macOS and be difficult to test. Adding a second background sampler was rejected
because it would duplicate process scans and remote SSH traffic.

## Technical debt avoided or accepted

The optional wire field preserves legacy row parsing without introducing a new
protocol version. GPU utilization remains unavailable on drivers that expose no
`gpu_busy_percent` or IOKit utilization property.

## Validation

- `cmake -S . -B build-macos`
- `cmake --build build-macos -j4`
- `ctest --test-dir build-macos --output-on-failure` (4/4 passed)
- Compiled `src/platform/linux/Gpu.cpp` independently with C++23 and warning
  flags on macOS.

## Rollback notes

Revert this commit to remove menu bar preferences and derived metrics. New wire
readers remain compatible with old eight-field GPU rows.

## Files touched

- `src/gui/MenuBarMetrics.*`
- `src/app/Config.*`
- `src/model/Types.hpp`
- `src/model/SnapshotWire.cpp`
- `src/platform/linux/Gpu.cpp`
- `src/platform/macos/MacGpu.*`
- `tests/unit/test_menu_bar_metrics.cpp`
- `tests/unit/test_config.cpp`
- `tests/unit/test_snapshot_wire.cpp`
