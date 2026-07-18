# feat: add ssh remote actions

Commit anchor: `36243dc`
Date: 2026-07-18

## Context

OIT can attach from macOS to a remote Linux host through `SshTargetBackend`, sample the remote `oitctl`, and render the Linux snapshot locally. The GUI action workers already route process, service, and disk actions through `TargetBackend` capabilities.

## Problem

SSH targets still advertised administrative actions as unsupported even when the remote Linux host had the full local Linux backend available. That made remote attach useful for monitoring, but less complete than local Linux for process signals, service actions, and disk maintenance actions.

## Change

Added a small internal remote action protocol behind `--remote-action-v1`. The local SSH backend now transports process, service, and disk action requests to the remote `oitctl`, which executes them through its local target backend and returns an action result via exit code and message. SSH action arguments are shell-quoted before reaching the remote shell. The SSH target now advertises the supported remote Linux action capabilities, and tests cover parser behavior, argv generation, quoting, success, and failure propagation.

## Why this approach

The SSH backend remains a transport layer: it does not duplicate Linux `kill`, `systemctl`, cgroup, or disk-action logic. Keeping action names in a shared `TargetActionProtocol` module lets the parser, app, tests, and SSH backend use the same vocabulary.

## Alternatives considered

Directly running `kill`, `systemctl`, `sync`, or `fstrim` from the SSH backend would work for a subset of actions, but it would duplicate and drift from `LocalLinuxBackend`. A richer action wire format was not needed yet because current actions only require a success boolean and a short message.

## Technical debt avoided or accepted

This avoids splitting remote Linux administration from the existing target abstraction. It accepts that service overrides, startup edits, and deeper process/service detail commands still need dedicated remote protocols because they carry larger structured content.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --remote-action-v1 disk sync-all`
- `./build-macos/oitctl --ssh 127.0.0.1 --remote-action-v1 disk sync-all`
- `./build-macos/oitctl --once --json --processes 2 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to return SSH targets to read-mostly monitoring with snapshot-derived process and service details only. Local Linux and local macOS actions remain independent.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/app/App.cpp`
- `src/app/Command.cpp`
- `src/app/Command.hpp`
- `src/target/SshTargetBackend.cpp`
- `src/target/SshTargetBackend.hpp`
- `src/target/TargetActionProtocol.cpp`
- `src/target/TargetActionProtocol.hpp`
- `tests/unit/test_command.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
