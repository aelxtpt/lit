# feat: add native macOS menu bar widgets

Commit anchor: `8e80433`
Date: 2026-07-20

## Context

OIT already produced a testable menu bar telemetry model from the same local
macOS or remote Linux snapshot stream used by the main GUI. The remaining work
was to expose that model through native macOS controls and define the resident
application lifecycle.

## Problem

Users had to keep the Vulkan window visible to follow CPU, memory, GPU, and
network activity. There was no compact native surface, no way to keep collection
running after closing the main window, and no lifecycle integration for opening,
quitting, or relaunching an elevated session from menu bar mode.

## Change

Added four independent `NSStatusItem` widgets and a shared `NSPopover` with
AppKit charts, summaries, top process/interface lists, per-device GPU details,
sample age, paused/stale/error states, and application commands. Settings apply
immediately while persistence remains tied to Save Preferences.

Closing the window now switches a normal macOS session to accessory mode only
when the resident preference and at least one widget are enabled. Collection and
AppKit events continue while Vulkan rendering is suspended. Opening a widget
restores the window, Dock presence, focus, and optional Settings selection; quit
and administrator relaunch remove all status items before shutdown.

## Why this approach

Native AppKit status items and popovers match macOS behavior, accessibility,
appearance, and SF Symbols without adding another cross-platform tray
dependency. The views consume the existing metrics tracker, so they do not own
sampling threads or duplicate SSH traffic.

## Alternatives considered

Rendering menu extras through SDL/ImGui was rejected because SDL does not own
the macOS status bar and would require a non-native floating-window substitute.
A third-party tray library would reduce a small amount of bridge code but add a
dependency while still requiring custom AppKit content and lifecycle handling.

## Technical debt avoided or accepted

The AppKit implementation is isolated under `src/platform/macos`, and the main
GUI only exchanges settings, metrics, health, and commands through a C++ facade.
Multi-GPU targets show every device and switch to a scrollable body after three
rows. Linux tray support and launch-at-login remain intentionally out of scope.

## Validation

- Debug and Release CMake builds completed on macOS arm64.
- `ctest --test-dir build-macos --output-on-failure` passed 4/4 tests.
- `ctest --test-dir build-release-macos --output-on-failure` passed 4/4 tests.
- Inspected CPU, memory, GPU, and network popovers with live local telemetry.
- Confirmed dark and light appearance, paused/manual refresh, Settings routing,
  resident close behavior, and `Quit OIT` cleanup.
- Generated `oit-0.1.0-macOS-arm64.dmg`, mounted it, and passed
  `codesign --verify --deep --strict`.
- Ran `OIT.app` directly from the mounted DMG and confirmed enabled widgets keep
  the packaged process resident after its window closes.

Runtime SSH disconnection visuals were not exercised against a live Linux host
in this pass; stale/error retention and remote deltas are covered by the shared
tracker behavior and unit tests added in the preceding commit.

## Rollback notes

Revert this commit to remove the native menu bar surface and restore the previous
last-window shutdown behavior. The menu bar configuration fields and telemetry
tracker can remain without affecting GUI startup because all widgets default to
disabled.

## Files touched

- `src/platform/macos/MacMenuBar.*`
- `src/platform/macos/MacMenuBarContent.*`
- `src/platform/macos/MacApplication.*`
- `src/gui/GuiApp.cpp`
- `src/gui/sections/GuiStateConnectionsInfoSettings.inc`
- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
