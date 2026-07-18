# feat: add macos process threads

Commit anchor: `73506e0`
Date: 2026-07-18

## Context

OIT's process details UI already has a thread tab backed by Linux `/proc` data. The macOS backend reported process thread counts in the main process list, but the detailed thread list remained empty.

## Problem

macOS exposes per-process thread IDs and scheduler state through `libproc`, but the local backend did not collect them. The shared `Tid` model was also 32-bit, which is too small for Darwin's 64-bit thread IDs.

## Change

Added a `MacProcessDetailsProvider` that reads thread IDs with `PROC_PIDLISTTHREADS`, fetches `proc_threadinfo` records, and maps them to OIT `ThreadInfo`. The macOS backend now fills `ProcessDetails::threads`, the UI prints 64-bit thread IDs, and Linux `/proc` parsing now reads TIDs through `stoll` into the widened model type.

## Why this approach

The provider keeps Darwin-specific `proc_pidinfo` handling outside `LocalMacBackend` while matching the existing platform collector style. Using `PROC_PIDTASKINFO` to size the thread buffer avoids relying on a null-buffer query that returns `ENOMEM` on this macOS environment.

## Alternatives considered

Leaving the model as a 32-bit `Tid` would work for Linux but risk truncating macOS thread IDs. A larger macOS process-details refactor could also add memory maps and environment reads, but threads are an isolated parity improvement with direct UI value.

## Technical debt avoided or accepted

The change avoids silently narrowing Darwin thread IDs. It accepts that macOS process memory maps and environment details remain separate gaps to address later, and that thread CPU is mapped from the instantaneous scaled value exposed by `libproc`.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to remove the macOS thread provider and return process detail thread lists to their prior behavior. The `Tid` widening is only used by thread rendering and Linux parsing, so rollback should also restore the previous `%d` UI formatting and `/proc` TID parsing.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/gui/sections/GuiStateModals.inc`
- `src/model/Types.hpp`
- `src/platform/linux/Procfs.cpp`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacProcessDetails.cpp`
- `src/platform/macos/MacProcessDetails.hpp`
- `tests/unit/test_mac_process_details.cpp`
- `tests/unit/test_main.cpp`
