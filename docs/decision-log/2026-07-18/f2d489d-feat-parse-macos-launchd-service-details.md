# feat: parse macos launchd service details

Commit anchor: `f2d489d`
Date: 2026-07-18

## Context

The macOS backend could call `launchctl print` for service details, but the GUI
summary fields mostly stayed generic. The raw status text was available, yet
important launchd fields were not promoted into the shared `ServiceDetails`
model.

## Problem

Service parity depends on more than action buttons. A selected macOS launchd unit
should show its plist path, type, running state, program path, pid when present,
and last exit status in the same details surfaces used by other targets.

## Change

Added `apply_launchd_print_details`, a focused parser for simple `key = value`
lines from `launchctl print`. The macOS backend now applies it after collecting
status lines. Unit tests cover the mapping for plist path, type, state, program,
and exit status.

## Why this approach

The parser intentionally handles only stable top-level assignments and leaves the
full raw `launchctl print` output available in `status_lines`. This improves the
shared model without pretending launchd has systemd's exact dependency and log
semantics.

## Alternatives considered

One option was to leave all parsing to the UI, but that would duplicate
launchd-specific logic outside the backend. Another option was to parse the full
nested launchd output, which would be larger and more brittle than the fields the
current UI can use.

## Technical debt avoided or accepted

Avoided debt: launchd parsing stays in the macOS platform helper. Accepted debt:
nested launchd sections such as endpoints, environment, and coalitions are still
raw text only.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`
- source line count check for `src` and `tests`

## Rollback notes

Revert this commit to keep `launchctl print` output as raw status lines without
promoting details into the shared service summary.

## Files touched

- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacLaunchd.*`
- `tests/unit/test_mac_launchd.cpp`
