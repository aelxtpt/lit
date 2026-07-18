# fix: preserve macos icon after elevation

Commit anchor: `8451b29`
Date: 2026-07-18

## Context

The macOS administrator relaunch invokes the executable inside `oit-gui.app` directly so the authenticated process retains root privileges. The bundle previously had an empty `CFBundleIconFile` and no macOS icon resource.

## Problem

After elevation, macOS could not recover OIT's application icon through LaunchServices and displayed a generic process icon. `SDL_SetWindowIcon` alone was insufficient for the Dock identity of a directly launched macOS executable.

## Change

The macOS bundle now contains `OIT.icns`, declares it through `CFBundleIconFile`, and carries the 512px PNG used at runtime. A small Objective-C++ AppKit adapter assigns that PNG to `NSApplication.applicationIconImage` during GUI startup, covering both LaunchServices startup and the direct executable path used by elevation.

A CMake packaging test verifies the Info.plist entry and both icon resources on every macOS GUI test run.

## Why this approach

The bundle metadata fixes Finder and normal application identity, while the AppKit assignment addresses the elevated process without changing the secure relaunch mechanism. Both layers use the existing OIT artwork and remain isolated to the macOS GUI build.

## Alternatives considered

Relaunching with `open -a` would preserve LaunchServices presentation but does not reliably preserve root execution because `open` delegates launch to the user's session. Relying only on SDL would leave the Dock behavior dependent on backend implementation details.

## Technical debt avoided or accepted

The platform-specific code is isolated in `MacApplication.mm` rather than introducing Objective-C syntax into the main GUI. The repository accepts a generated 1.1 MB ICNS resource to provide standard macOS icon sizes without a packaging-time dependency on Xcode's asset compiler.

## Validation

- `cmake -S . -B build-macos`
- `cmake --build build-macos --target oit-gui`
- `plutil -p build-macos/oit-gui.app/Contents/Info.plist`
- `iconutil -c iconset build-macos/oit-gui.app/Contents/Resources/OIT.icns`
- `otool -L build-macos/oit-gui.app/Contents/MacOS/oit-gui`
- Launched `build-macos/oit-gui.app/Contents/MacOS/oit-gui` directly and verified that macOS registered the process as bundle `io.github.aelxtpt.oit`.
- `ctest --test-dir build-macos --output-on-failure`
- `git diff --check`

## Rollback notes

Revert this commit to remove AppKit icon assignment and the macOS bundle resources. The administrator relaunch will continue to work but may return to the generic icon.

## Files touched

- `packaging/icons/macos/OIT.icns`
- `src/platform/macos/MacApplication.hpp`
- `src/platform/macos/MacApplication.mm`
- `src/gui/GuiApp.cpp`
- `cmake/VerifyMacBundleIcon.cmake`
- `CMakeLists.txt`
