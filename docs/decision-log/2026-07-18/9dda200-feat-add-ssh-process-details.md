# feat: add ssh process details

Commit anchor: `9dda200`
Date: 2026-07-18

## Context

OIT can now attach from macOS to a remote Linux host by sampling the remote
`oitctl` snapshot wire output over SSH. The GUI workers route through
`TargetBackend`, but the SSH backend only implemented top-level snapshot
sampling.

## Problem

Selecting a process on an SSH target still fell back to the base unsupported
process-details behavior. That made remote monitoring feel shallower than local
monitoring even though the snapshot already contains enough process and socket
data for a useful basic details view.

## Change

`SshTargetBackend` now advertises `process_details` and implements
`read_process_details(pid)`. It samples the remote target with services/startup
disabled and connections enabled, then builds a `ProcessDetails` object from the
snapshot's process rows and sockets: selected process info, parent, children,
socket ownership, and UID/GID-derived credentials. README and the feature map
now describe basic remote process details.

## Why this approach

This adds visible remote-monitoring parity without introducing a second wire
protocol yet. It reuses the existing snapshot model and keeps CLI/GUI behavior
behind the same target abstraction.

## Alternatives considered

One option was to add a dedicated remote process-details command immediately.
That would eventually be needed for file descriptors, maps, environment,
namespaces, and cgroups, but it is larger than necessary for a first useful
remote details view. Another option was to leave the base unsupported behavior,
which would keep the GUI remote target less useful.

## Technical debt avoided or accepted

Avoided debt: SSH process details no longer bypass `TargetBackend` or scrape UI
text. Accepted debt: these are snapshot-derived details, not deep `/proc`
details; richer remote inspection still needs an explicit process-details wire
command.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The invalid-host SSH smoke intentionally exits with code 1 and confirms remote
snapshot failures are still reported cleanly.

## Rollback notes

Revert this commit to return SSH process details to the base unsupported
capability while preserving snapshot monitoring.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/target/SshTargetBackend.*`
- `tests/unit/test_ssh_target_backend.cpp`
