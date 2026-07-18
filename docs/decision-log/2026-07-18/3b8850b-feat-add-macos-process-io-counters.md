# feat: add macos process io counters

Commit anchor: `3b8850b`
Date: 2026-07-18

## Context

OIT's Linux process table includes per-process cumulative read/write bytes from `/proc/<pid>/io` and uses those counters to calculate read/write rates across samples. The macOS backend already had process CPU, memory, file descriptor, thread, environment, and memory-map data, but process I/O counters remained empty.

## Problem

macOS exposes process disk I/O counters through `proc_pid_rusage`, but OIT did not read `ri_diskio_bytesread` or `ri_diskio_byteswritten`. That left the process table and GUI I/O columns less useful on local macOS targets.

## Change

Added `MacProcessDetailsProvider::read_io_counters` backed by `proc_pid_rusage(RUSAGE_INFO_CURRENT)`. `LocalMacBackend::read_process_info` now fills `ProcessInfo::read_bytes` and `write_bytes`, and `assign_process_metrics` stores previous byte counters to compute `read_bytes_per_sec` and `write_bytes_per_sec` between samples. Tests cover pure counter mapping and a live current-process rusage read.

## Why this approach

`proc_pid_rusage` is the native public libproc source for these counters and fits the existing macOS process-details provider. Reusing the same rate calculation shape as the Linux sampler keeps behavior consistent across target backends.

## Alternatives considered

Leaving I/O rates at zero would preserve a visible parity gap. Shelling out to tools such as `ps` or `iotop` would add brittle parsing and privilege variance. eBPF-style per-process I/O is Linux-specific and not a macOS equivalent.

## Technical debt avoided or accepted

The change avoids adding another process-specific module for one rusage read. It accepts that protected processes may fail `proc_pid_rusage`, in which case counters remain zero, matching the backend's existing graceful degradation style.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 5 --no-services --no-startup --no-connections | rg "^PROC" | head -5`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to stop reading macOS process I/O counters and return read/write process metrics to zero on local macOS targets. Other macOS process details remain independent.

## Files touched

- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacBackend.hpp`
- `src/platform/macos/MacProcessDetails.cpp`
- `src/platform/macos/MacProcessDetails.hpp`
- `tests/unit/test_mac_process_details.cpp`
