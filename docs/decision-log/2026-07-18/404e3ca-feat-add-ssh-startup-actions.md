# feat: add ssh startup actions

Commit anchor: `404e3ca`
Date: 2026-07-18

## Context

SSH Linux targets already transport process, service, systemd override, and disk actions to a remote `oitctl`. Local Linux and macOS targets both route startup enable/disable/save operations through `TargetBackend::run_startup_action`.

## Problem

Remote Linux startup entries were visible in snapshots, but GUI startup actions still fell back to unsupported behavior for SSH targets. Saving a startup entry also carries multi-line desktop-entry content, so it needs the same stdin-safe transport used for service overrides.

## Change

Added `startup enable`, `startup disable`, and `startup save` to the internal `--remote-action-v1` protocol. `SshTargetBackend` now advertises startup actions and forwards startup requests to the remote `oitctl`, piping stdin for `save`. The app reads stdin for remote startup saves, and tests cover parsing, remote argv construction, stdin transport, and capability advertisement.

## Why this approach

The remote Linux backend remains the authority for editing XDG startup entries. The SSH backend only transports the target action and content, which keeps local and remote behavior aligned behind the virtual backend interface.

## Alternatives considered

Passing desktop-entry content as a shell argument would create quoting and size risks. Reimplementing XDG desktop-entry editing directly in the SSH backend would duplicate `LocalLinuxBackend` and make remote behavior drift from local validation.

## Technical debt avoided or accepted

This closes the remaining remote startup-action gap without adding a second Linux implementation. It accepts that deep process/service details over SSH still need richer structured protocols.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --remote-action-v1 startup enable --path /tmp/demo.desktop`
- `printf '[Desktop Entry]\nName=Demo\nExec=/bin/true\n' | ./build-macos/oitctl --remote-action-v1 startup save --path /tmp/demo.desktop --stdin`
- `./build-macos/oitctl --ssh 127.0.0.1 --remote-action-v1 startup enable --path /tmp/demo.desktop`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -12`

The local macOS startup smokes intentionally exit with code 1 because `/tmp/demo.desktop` is not a safe launchd plist path. The localhost SSH smoke intentionally exits with code 1 in this sandbox and confirms controlled SSH failure handling.

## Rollback notes

Revert this commit to return SSH startup actions to unsupported behavior while preserving remote snapshots and other remote action transports.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/app/App.cpp`
- `src/app/Command.cpp`
- `src/target/SshTargetBackend.cpp`
- `src/target/SshTargetBackend.hpp`
- `src/target/TargetActionProtocol.cpp`
- `src/target/TargetActionProtocol.hpp`
- `tests/unit/test_command.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
