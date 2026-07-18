# fix: read launchd disabled states on macos

Commit anchor: `7ef8616`
Date: 2026-07-18

## Context

The macOS launchd action layer can enable and disable service labels, but the
startup inventory still assumed every plist was enabled. That made the GUI
toggle state unreliable for launchd entries.

## Problem

`launchctl print-disabled` is the source that reflects launchd's persistent
enabled/disabled overrides. Without parsing it, OIT could show disabled
LaunchAgents or LaunchDaemons as enabled and offer the wrong next action.

## Change

Added a parser for `launchctl print-disabled` output to `MacLaunchd` and used it
from the macOS startup inventory. LaunchDaemons read the `system` domain, while
LaunchAgents read the current `gui/<uid>` domain. Entries still default to
enabled when launchd does not list an override.

## Why this approach

The parser is kept next to the launchd command helpers so macOS-specific text
formats stay out of the generic model and GUI. Unit tests cover enabled,
disabled, and malformed lines without requiring any host launchd mutation.

## Alternatives considered

One option was to keep startup enabled state as a future task, but the new GUI
toggle made that misleading. Another option was to shell out per plist label,
which would be slower and noisier than parsing the domain-level state once.

## Technical debt avoided or accepted

Avoided debt: startup state now follows launchd's domain-level disabled map.
Accepted debt: the inventory still uses plist filenames as labels; reading the
`Label` key from plist content would be more precise for unusual files.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`
- source line count check for `src` and `tests`

## Rollback notes

Revert this commit to return macOS startup plist inventory to default-enabled
behavior.

## Files touched

- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacLaunchd.*`
- `tests/unit/test_mac_launchd.cpp`
