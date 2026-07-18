# feat: add ssh service details wire

Commit anchor: `40625fe`
Date: 2026-07-18

## Context

SSH Linux targets can already sample remote telemetry and now have a dedicated
process-details protocol. Service details were still reconstructed from the
service list in the latest snapshot.

## Problem

Snapshot-derived service details only preserve broad unit state. They miss the
deeper `systemctl show`, `systemctl status`, `journalctl`, and `systemctl cat`
data that local Linux service details expose, including unit file content,
relationships, resource fields, and recent journal lines.

## Change

Added a dedicated `OIT-SERVICE-DETAILS-V1` wire format and an internal
`--service-details-wire-v1 --unit UNIT --scope SCOPE --journal-lines N` command
path. `SshTargetBackend` now requests this payload from the remote `oitctl`,
parses it locally, and falls back to snapshot-derived service details when an
older remote binary does not support the new command.

## Why this approach

The remote Linux backend remains responsible for systemd access and privilege
behavior. The SSH backend only transports structured service details, preserving
the target abstraction and avoiding a parallel systemd implementation on macOS.

## Alternatives considered

Extending the snapshot wire with status, journal, and unit-file lines would make
normal refreshes much heavier. Passing raw human-readable output would make the
GUI parse unstable text instead of a versioned wire protocol.

## Technical debt avoided or accepted

This closes the remote service-detail depth gap while keeping compatibility with
older remote hosts through the existing snapshot fallback. The wire helpers
duplicate the small field-escaping pattern used by the existing snapshot and
process-detail protocols; a future cleanup can centralize that once the protocol
set stabilizes.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --service-details-wire-v1 --unit com.apple.Dock.agent --scope gui --journal-lines 2`
- `git diff --check`
- `find src tests -name '*.cpp' -o -name '*.hpp' | sort | xargs wc -l | sort -nr | head -20`

## Rollback notes

Revert this commit to return SSH service details to snapshot-derived data while
preserving remote snapshots, process details, and action transports.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/app/App.cpp`
- `src/app/Command.cpp`
- `src/app/Command.hpp`
- `src/model/ServiceDetailsWire.cpp`
- `src/model/ServiceDetailsWire.hpp`
- `src/target/SshTargetBackend.cpp`
- `src/target/SshTargetBackend.hpp`
- `tests/unit/test_command.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_service_details_wire.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
