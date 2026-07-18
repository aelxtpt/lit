# feat: add macos process environment

Commit anchor: `b0d9f52`
Date: 2026-07-18

## Context

Linux process details in OIT include environment variables from `/proc/<pid>/environ`, and the GUI already has an Environment tab. The local macOS backend now has a dedicated process-details provider for threads and memory maps, but still left environment empty.

## Problem

macOS can expose a process' launch arguments and environment through `sysctl` with `KERN_PROCARGS2` when permissions allow it. Without parsing that buffer, macOS process details remained visibly shallower than Linux for processes owned by the current user.

## Change

Added a testable `KERN_PROCARGS2` parser and a `MacProcessDetailsProvider::read_environment` method. The macOS backend now fills `ProcessDetails::environment`, and unit tests cover synthetic parsing, truncated buffers, and a live current-process environment smoke.

## Why this approach

The implementation stays inside `MacProcessDetailsProvider`, keeping Darwin-specific `sysctl` parsing out of `LocalMacBackend`. It mirrors the Linux behavior by returning a map of `KEY=VALUE` entries while gracefully returning an empty map when macOS denies or omits the data.

## Alternatives considered

Shelling out to `ps` or reading another process through debugging APIs would be more brittle or require broader permissions. Extending the snapshot protocol was unnecessary because this commit is about local macOS process details rather than remote detail transport.

## Technical debt avoided or accepted

The change avoids logging or exposing environment values during tests. It accepts that macOS may return no environment for protected processes and that the parser does not preserve duplicate keys, matching the existing Linux map behavior.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to leave macOS process environment details empty again. Threads and memory maps remain in the same provider and do not depend on environment parsing.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacProcessDetails.cpp`
- `src/platform/macos/MacProcessDetails.hpp`
- `tests/unit/test_mac_process_details.cpp`
