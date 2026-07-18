# feat: add macos disk busy estimate

Commit anchor: `182b074`
Date: 2026-07-18

## Context

macOS disk samples now include cumulative IOKit read/write operation counts, sectors, and read/write time totals. The previous macOS disk-rate change used those counters for throughput, IOPS, and average latency.

## Problem

The disk busy/utilization field remained zero on macOS even when the provider had enough cumulative timing data to compute a conservative estimate. The GUI's disk workspace therefore had less live signal on macOS than on Linux.

## Change

Extended `assign_macos_disk_rates` to estimate `utilization_percent` from the delta of cumulative read and write milliseconds over the elapsed sample interval, clamped to 0..100. Unit tests cover the normal estimate, counter reset behavior, and clamping.

## Why this approach

The estimate stays in the macOS disk-rate helper with the other derived counters and uses only public IOKit values the provider already collects. It does not fill queue depth, because IOKit does not provide a direct equivalent to Linux weighted I/O time here.

## Alternatives considered

Leaving busy percent at zero would be conservative but waste useful timing data. Treating the estimate as queue depth or adding private storage-driver calls would overstate what the public counters can prove.

## Technical debt avoided or accepted

This avoids private API dependencies and keeps the estimate explicitly derived. It accepts that macOS busy percent is an approximation from read/write service time and may differ from Linux `/proc/diskstats` `io_ms` semantics.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 0 --no-services --no-startup --no-connections | rg "^DISK"`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

Note: `--once` shows zero derived disk rates and busy values on the first sample because the backend needs a previous sample to compute deltas. The pure rate helper is covered by unit tests.

## Rollback notes

Revert this commit to keep macOS disk throughput, IOPS, and latency while returning disk busy percent to zero.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacDisk.cpp`
- `tests/unit/test_mac_disk.cpp`
