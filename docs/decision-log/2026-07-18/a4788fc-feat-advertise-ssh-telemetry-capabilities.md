# feat: advertise ssh telemetry capabilities

Commit anchor: `a4788fc`
Date: 2026-07-18

## Context

The SSH target backend samples a remote Linux `oitctl` snapshot and parses the full snapshot wire payload locally. That payload can include read-only telemetry such as GPU samples, sensors, and Linux eBPF snapshot data.

## Problem

`SshTargetBackend::capabilities()` only advertised the broad snapshot sections and process/service details. It did not mark GPU, sensor, or eBPF event telemetry as supported, even though the backend can render those fields when the remote Linux host reports them.

## Change

Marked SSH targets as supporting `bpf_events`, `sensors`, and `gpus` for read-only telemetry. The SSH backend test now verifies those capabilities while also asserting administrative service actions remain disabled. README and the feature map now describe remote SSH support as read-only telemetry plus basic snapshot-derived details.

## Why this approach

This keeps the capability model aligned with the actual snapshot transport without pretending remote administrative actions exist. It also helps the macOS-hosted remote Linux path present the same read-only monitoring categories as the remote Linux backend can provide.

## Alternatives considered

Leaving the capabilities unset would be conservative, but it would understate the remote monitoring surface. Adding remote action capabilities was not appropriate because there is no action command protocol over SSH yet.

## Technical debt avoided or accepted

The change avoids conflating read-only telemetry with administrative actions. It accepts that capabilities are still static for the SSH backend rather than negotiated from a live remote version handshake.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to return SSH target capabilities to the previous narrower read-only set. Snapshot parsing itself is unchanged.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/target/SshTargetBackend.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
