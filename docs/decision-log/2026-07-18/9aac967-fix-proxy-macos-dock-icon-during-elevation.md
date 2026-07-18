# fix: proxy macos dock icon during elevation

Commit anchor: `9aac967`
Date: 2026-07-18

## Context

OIT launches its macOS GUI executable through AppleScript's administrator authorization so the relaunched process retains effective UID 0. macOS starts that executable under `authtrampoline` instead of through the normal LaunchServices bundle path.

## Problem

The elevated GUI was registered with the correct bundle identifier and icon resources, but the Dock still rendered a generic icon. Assigning `NSApplication.applicationIconImage` and a custom `NSDockTile` could not override the Dock identity created for the root process by `authtrampoline`.

## Change

The standard-user OIT process now forks the authorization command and remains alive as the foreground Dock owner while the root GUI runs. The elevated child is marked through `OIT_MACOS_ELEVATED_GUI=1` and configures AppKit with the accessory activation policy before creating its window, preventing a second generic Dock tile.

After the original SDL window shuts down, a small AppKit proxy loop keeps the correctly identified bundle in the Dock until the authorization process exits. Reopening or attempting to activate that Dock owner forwards activation to the elevated OIT instance. The unit-test target now links the macOS AppKit adapter so the relaunch path remains covered.

## Why this approach

Opening the bundle through `open` preserves its icon but LaunchServices launches it as the console user, losing administrator privileges. Keeping the authenticated GUI as the visible worker and the original bundle process as its Dock owner preserves both requirements without introducing a persistent privileged service or changing the existing authorization prompt.

## Alternatives considered

Setting a custom `NSDockTile` on the root application was tested and still produced the generic icon. Launching the bundle with elevated `open -n` was also tested: the resulting GUI ran as UID 501 rather than UID 0. A dedicated privileged helper would keep the GUI entirely unprivileged, but requires a larger signed-helper, IPC, installation, and lifecycle design beyond this focused UI correction.

## Technical debt avoided or accepted

The proxy behavior is isolated to `MacApplication.mm`; Linux elevation remains unchanged. The standard-user process intentionally remains alive for the lifetime of the elevated GUI, and its delegate rejects direct termination so a Dock quit cannot orphan the root window. A future signed privileged-helper architecture could replace this two-process presentation model.

## Validation

- `cmake -S . -B build-macos`
- `cmake --build build-macos -j4`
- `ctest --test-dir build-macos --output-on-failure`
- `git diff --check`
- Exercised the complete in-app **Run as Administrator** flow and confirmed the application icon remains visible after authorization.
- Confirmed with `ps` that the GUI process runs as UID 0 while the Dock-owner process runs as UID 501.
- Confirmed with `lsappinfo` that the UID 501 process is `Foreground`, the UID 0 process is `UIElement`, and bundle activation brings the UID 0 window to the front.

## Rollback notes

Revert this commit to return to replacing the GUI process with `osascript`. Administrator relaunch will still work, but macOS will again expose the root process as a generic Dock tile.

## Files touched

- `CMakeLists.txt`
- `src/gui/GuiApp.cpp`
- `src/gui/GuiPrivileges.cpp`
- `src/platform/macos/MacApplication.hpp`
- `src/platform/macos/MacApplication.mm`
- `tests/unit/test_gui_privileges.cpp`
