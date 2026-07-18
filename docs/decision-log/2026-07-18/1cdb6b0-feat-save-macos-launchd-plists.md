# feat: save macos launchd plists

Commit anchor: `1cdb6b0`
Date: 2026-07-18

## Context

The macOS backend already listed LaunchAgent and LaunchDaemon plist startup
entries and could enable or disable them through launchd labels. The GUI startup
editor already had a generic save action, but macOS returned an explicit
unsupported result for plist saves.

## Problem

Saving arbitrary plist text is riskier than saving Linux `.desktop` entries:
launchd plists must remain syntactically valid, carry a safe `Label`, and avoid
writing outside expected launchd startup locations. Without that, adding save
support would make macOS parity broader but less safe.

## Change

Added macOS plist save support for editable launchd startup entries. The backend
now accepts save requests for existing plists under `/Library/LaunchAgents`,
`/Library/LaunchDaemons`, or the current user's `~/Library/LaunchAgents`, rejects
paths outside those roots, validates content with `/usr/bin/plutil -lint`, and
extracts the `Label` with `plutil` to ensure it is safe and matches the file
name. The startup edit modal now uses neutral "startup entry" wording, and the
README/feature map describe validated plist editing.

## Why this approach

Using `plutil` keeps plist validation aligned with macOS instead of adding a
home-grown XML/property-list parser. The path guard keeps OIT from writing
system-protected Apple plists or arbitrary files while still supporting the
LaunchAgent/LaunchDaemon locations an operator would normally edit.

## Alternatives considered

One option was to keep plist save unsupported until a full plist writer existed.
That left the GUI editor less useful on macOS. Another option was to accept raw
writes anywhere, but that would be too permissive for an administrative tool.

## Technical debt avoided or accepted

Avoided debt: plist editing now has native validation and path checks instead of
string-only heuristics. Accepted debt: this supports text plist editing for
existing startup entries; creating new plist entries and richer structured plist
editing remain future UX work.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The invalid-host SSH smoke intentionally exits with code 1 and confirms remote
target errors are still controlled after the macOS startup-action change.

## Rollback notes

Revert this commit to return macOS startup plist saves to the unsupported
capability path while keeping launchd enable/disable actions.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/gui/sections/GuiStateModals.inc`
- `src/platform/macos/MacLaunchd.*`
- `tests/unit/test_mac_launchd.cpp`
