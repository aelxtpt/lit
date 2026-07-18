# feat: add ssh service override writes

Commit anchor: `cd9a7f3`
Date: 2026-07-18

## Context

OIT's SSH Linux target already sampled remote snapshots and transported process, service, and disk actions through the remote `oitctl`. The GUI service override worker routes through `TargetBackend::write_service_override`, but SSH targets still used the base unsupported implementation.

## Problem

Remote Linux service management was incomplete from a macOS host: ordinary systemd actions worked, but creating a systemd drop-in override still required direct local access to the Linux machine. Override content is multi-line text, so passing it as a shell argument would be brittle and unsafe.

## Change

Added a `service-override write` command to the internal `--remote-action-v1` protocol. `App` reads override content from stdin for that command, and `SshTargetBackend::write_service_override` now sends the content through SSH stdin while invoking the remote `oitctl`. The SSH runner now carries argv plus optional stdin input, and SSH targets advertise service override capability. Tests cover CLI parsing, remote argv construction, stdin transport, and capability advertisement.

## Why this approach

The remote `oitctl` still executes the override through its local Linux backend, so the SSH backend remains a transport layer instead of duplicating `systemctl edit` behavior. Stdin keeps multi-line override content out of remote shell arguments and works with the existing local Linux `SystemdProvider::write_override` stdin path.

## Alternatives considered

Encoding the override content into a command-line argument would avoid changing the runner, but it would create quoting, size, and shell-safety risks. Reimplementing systemd override writes directly in the SSH backend would duplicate Linux backend behavior and drift from local validation.

## Technical debt avoided or accepted

This avoids treating structured remote administration as ad hoc shell snippets. It accepts that SSH startup-entry edits still need a similar stdin-capable remote protocol before they can reach parity with local Linux startup editing.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `printf '[Service]\nNice=5\n' | ./build-macos/oitctl --remote-action-v1 service-override write --unit demo.service --scope system --stdin`
- `./build-macos/oitctl --ssh 127.0.0.1 --remote-action-v1 service-override write --unit demo.service --scope system --stdin`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -12`

The local macOS override smoke intentionally exits with code 1 and reports the target unsupported message. The localhost SSH smoke intentionally exits with code 1 in this sandbox and confirms controlled SSH failure handling.

## Rollback notes

Revert this commit to return SSH service override writes to the base unsupported target behavior. Remote snapshot sampling and ordinary remote actions are otherwise independent.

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
