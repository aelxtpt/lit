# feat: add ssh process details wire

Commit anchor: `8a544ed`
Date: 2026-07-18

## Context

OIT can attach from macOS to a remote Linux host by sampling the remote `oitctl`
over SSH. The SSH target already advertised process details, but it reconstructed
them from the latest snapshot.

## Problem

Snapshot-derived process details only preserve broad process metadata plus
parent, children, and socket ownership. They do not carry the deeper Linux
details that the local backend can expose, such as threads, file descriptors,
memory maps, environment variables, credentials, namespaces, and cgroups.

## Change

Added a dedicated `OIT-PROCESS-DETAILS-V1` wire format and an internal
`--process-details-wire-v1 --pid PID` command path. The app can now emit a
serialized `ProcessDetails` payload from any target backend. `SshTargetBackend`
first asks the remote `oitctl` for that payload, parses it locally, and falls
back to the old snapshot-derived details when an older remote binary does not
support the new command.

## Why this approach

The remote Linux host remains responsible for reading Linux-specific process
state, while the macOS-hosted frontend only transports structured data. Keeping
the detail protocol separate from the snapshot protocol avoids inflating
snapshot rows with heavy per-process data that is only needed on demand.

## Alternatives considered

Extending the snapshot wire with every process detail would make normal
monitoring heavier and duplicate data for every refresh. Scraping textual
process-detail output over SSH would be brittle and harder to version than a
small field-escaped wire format.

## Technical debt avoided or accepted

This removes the remaining remote deep-process-detail gap and keeps compatibility
with older remotes through the snapshot fallback. The service detail path still
uses snapshot-derived context; journal/status depth can be handled by a future
service-detail wire if needed.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --process-details-wire-v1 --pid 1`
- `git diff --check`
- `find src tests -name '*.cpp' -o -name '*.hpp' | sort | xargs wc -l | sort -nr | head -20`

`cmake --build build-macos --target format-check` was not available because this
build did not generate a `format-check` target.

## Rollback notes

Revert this commit to return SSH process details to snapshot-derived data while
preserving remote snapshots and action transports.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/app/App.cpp`
- `src/app/Command.cpp`
- `src/app/Command.hpp`
- `src/model/ProcessDetailsWire.cpp`
- `src/model/ProcessDetailsWire.hpp`
- `src/target/SshTargetBackend.cpp`
- `src/target/SshTargetBackend.hpp`
- `tests/unit/test_command.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_process_details_wire.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
