# refactor: remove obsolete remote runner

Commit anchor: `6d24fb1`
Date: 2026-07-18

## Context

OIT now has a real SSH `TargetBackend` that samples a remote Linux host through
the snapshot wire protocol. The older `RemoteRunner` path existed to delegate the
entire CLI execution over SSH before remote monitoring was part of the target
abstraction.

## Problem

Keeping both paths around made remote support look split-brained: CLI parsing
still exposed tests for old SSH argv delegation even though the app now routes
SSH targets through `SshTargetBackend`. That extra path could drift from the
backend implementation and confuse future GUI/action work.

## Change

Removed `RemoteRunner` from the build and format source lists, deleted its
source/header files, and dropped the command tests that only covered the
obsolete SSH delegation argv.

## Why this approach

The new backend is the single ownership point for remote snapshot sampling. With
the obsolete runner gone, CLI and GUI remote attach work from the same virtual
target layer, which keeps macOS-hosted remote Linux monitoring easier to evolve.

## Alternatives considered

One option was to leave `RemoteRunner` in place as a fallback. That would keep
dead production code around with no active caller. Another option was to move
its argv builder into the SSH backend tests, but those tests already validate
the backend command construction directly.

## Technical debt avoided or accepted

Avoided debt: remote SSH monitoring no longer has an unused command delegation
implementation. Accepted debt: historical decision-log entries still mention
`RemoteRunner` because they describe the state of those older commits.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The invalid-host SSH smoke intentionally exits with code 1 and confirms the
backend reports a controlled remote snapshot error.

## Rollback notes

Revert this commit to restore the old SSH CLI delegation helper and its argv
tests.

## Files touched

- `CMakeLists.txt`
- `docs/decision-log/2026-07-18/6d24fb1-refactor-remove-obsolete-remote-runner.md`
- `src/app/RemoteRunner.*`
- `tests/unit/test_command.cpp`
