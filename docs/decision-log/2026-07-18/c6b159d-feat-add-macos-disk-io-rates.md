# feat: add macos disk io rates

Commit anchor: `c6b159d`
Date: 2026-07-18

## Context

OIT's macOS target now reads cumulative block-storage counters from IOKit. The Linux target already converts cumulative diskstats values into per-sample read/write rates, IOPS, and latency fields.

## Problem

macOS disk snapshots exposed raw operation, sector, and timing counters but left the derived rate fields at zero. The GUI and wire format could therefore show disks and counters on macOS, but not live disk throughput or operation rates after the first sample.

## Change

Added a pure `assign_macos_disk_rates` helper in the macOS disk provider and wired `LocalMacBackend` to keep previous disk samples by name. Each macOS sample now computes read/write bytes per second, read/write IOPS, and average read/write latency when counters are monotonic. Unit tests cover normal counter deltas and counter-reset behavior.

## Why this approach

The implementation mirrors Linux's per-sample diff model while keeping disk-specific math in `MacDisk.*`, where the IOKit counter mapping already lives. The backend only owns temporal state, which keeps OS-specific collection isolated and testable.

## Alternatives considered

Duplicating the Linux sampler's private helper logic directly inside `MacBackend` would work but make the backend larger and harder to test. Introducing a shared cross-platform disk-rate module is possible later, but the Linux and macOS counter sources are still evolving independently, so a small macOS-local helper is lower risk now.

## Technical debt avoided or accepted

This avoids adding more private, untested rate math to the macOS backend. It accepts that macOS disk utilization percent and queue depth remain unavailable until a reliable native source for busy time and weighted I/O time is added.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 1 --no-services --no-startup --no-connections | rg "^DISK"`
- `./build-macos/oitctl --ssh 127.0.0.1 --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to leave macOS disk samples with cumulative IOKit counters only. The IOKit disk provider and mount fallback behavior remain independent.

## Files touched

- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacBackend.hpp`
- `src/platform/macos/MacDisk.cpp`
- `src/platform/macos/MacDisk.hpp`
- `tests/unit/test_mac_disk.cpp`
