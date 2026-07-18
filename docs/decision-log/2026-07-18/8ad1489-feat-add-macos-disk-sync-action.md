# feat: add macos disk sync action

Commit anchor: `8ad1489`
Date: 2026-07-18

## Context

The disk workspace had already moved through `TargetBackend`, but macOS still
used the default unsupported disk-action implementation. At least one action,
filesystem sync, has a direct Darwin equivalent.

## Problem

Keeping all disk actions unsupported on macOS understated the backend's parity.
At the same time, Linux fstrim and drop-caches do not have safe direct macOS
equivalents that should be triggered through the same buttons.

## Change

Added `MacDiskActions` and wired it into `LocalMacBackend`. macOS now advertises
disk action capability, implements filesystem sync with the native `sync()`
call, and returns explicit unsupported messages for fstrim and Linux
drop-caches semantics. Unit tests cover the supported and unsupported outcomes.

## Why this approach

Using the native syscall avoids shelling out for the one portable action. Keeping
the unsupported actions in the backend makes the GUI behavior honest without
adding platform-specific branching to the UI.

## Alternatives considered

One option was to leave disk actions entirely disabled until per-action
capabilities exist. That would miss a useful safe operation. Another option was
to map drop-caches to macOS memory pressure commands such as `purge`, but that is
not the same filesystem cache contract and can be disruptive.

## Technical debt avoided or accepted

Avoided debt: no Linux commands are invoked on macOS. Accepted debt: OIT still
has only a coarse `disk_actions` capability, so unsupported sub-actions are
reported at execution time.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

## Rollback notes

Revert this commit to return macOS disk actions to the generic unsupported
backend behavior.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.*`
- `src/platform/macos/MacDiskActions.*`
- `tests/unit/test_mac_disk_actions.cpp`
- `tests/unit/test_main.cpp`
