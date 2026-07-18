# fix: use portable gui font fallback

Commit anchor: `89417ea`
Date: 2026-07-18

## Context

The macOS GUI target can now be built once the Dear ImGui and ImPlot submodules
are initialized. Launching the built bundle exposed a runtime crash in the GUI
startup path.

## Problem

`GuiApp.cpp` always attempted to load a Linux JetBrains Mono font from
`/usr/share/fonts/...`. On macOS that file does not exist, and ImGui asserts
when `AddFontFromFileTTF` cannot load the requested font file. The app aborted
before opening its window.

## Change

Added a small platform-aware font candidate list. The GUI now checks candidate
paths before loading a TTF file, includes macOS system monospace fonts, and falls
back to ImGui's default font when no candidate exists.

## Why this approach

This keeps the existing preferred Linux font where available while making the
startup path robust on macOS. It avoids bundling a new font asset just to solve
the launch crash.

## Alternatives considered

Always using `AddFontDefault()` would be simpler but would drop the existing
Linux preferred font. Adding a vendored font would make packaging heavier and
unnecessary for this immediate portability fix.

## Technical debt avoided or accepted

The fix avoids a platform-specific hardcoded runtime dependency. It accepts that
font selection is still a small local helper in `GuiApp.cpp`; if GUI setup grows
further, it can move into a dedicated UI initialization module.

## Validation

- `cmake --build build-macos --target oit-gui`
- `open -n build-macos/oit-gui.app`
- `osascript -e 'delay 1' -e 'tell application "System Events" to exists process "OIT"'`
- `ctest --test-dir build-macos --output-on-failure`
- `git diff --check`
- `find src tests -name '*.cpp' -o -name '*.hpp' | sort | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to restore the previous hardcoded Linux font path. On macOS
that will make the GUI abort during startup unless the Linux font path exists.

## Files touched

- `src/gui/GuiApp.cpp`
