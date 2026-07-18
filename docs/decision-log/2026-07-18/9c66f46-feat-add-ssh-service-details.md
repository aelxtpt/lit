# feat: add ssh service details

Commit anchor: `9c66f46`
Date: 2026-07-18

## Context

The SSH target backend already samples remote Linux snapshots and recently began
returning basic process details from snapshot data. Service lists were visible
for remote targets, but selecting a service in the GUI still used the base
unsupported details path.

## Problem

Remote Linux monitoring from a macOS host should let operators inspect at least
the sampled state of a selected service. The snapshot already carries service
name, scope, load state, active state, sub-state, description, and kind, so
returning unsupported for service details left useful data unused.

## Change

`SshTargetBackend` now overrides `read_service_details`. It samples the remote
target with services enabled and startup/connections disabled, finds the
requested unit in the latest snapshot, and maps the sampled `ServiceUnit` fields
into a basic `ServiceDetails` response. Tests verify command construction and
field mapping. README and the feature map now describe basic remote process and
service details.

## Why this approach

This reuses the existing snapshot wire protocol and target abstraction, matching
the process-details approach without adding a separate remote command protocol
yet. It gives the GUI useful read-only behavior while leaving administrative
actions capability-gated.

## Alternatives considered

One option was to implement a full remote service-details command with
`systemctl show`, journal lines, and unit files. That is the right longer-term
shape for deep details, but it is a larger protocol addition. Another option was
to keep service details unsupported until actions exist, which would unnecessarily
limit read-only remote monitoring.

## Technical debt avoided or accepted

Avoided debt: no UI scraping or local-host service fallback was introduced.
Accepted debt: SSH service details are snapshot-derived and do not yet include
journal output, unit file contents, drop-ins, or remote administrative actions.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The invalid-host SSH smoke intentionally exits with code 1 and confirms remote
snapshot failures remain controlled.

## Rollback notes

Revert this commit to return SSH service details to the base unsupported
capability while preserving snapshot monitoring and process details.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/target/SshTargetBackend.*`
- `tests/unit/test_ssh_target_backend.cpp`
