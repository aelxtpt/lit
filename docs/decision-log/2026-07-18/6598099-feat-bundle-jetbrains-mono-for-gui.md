# feat: bundle jetbrains mono for gui

Commit anchor: `6598099`
Date: 2026-07-18

## Context

The GUI was designed around JetBrains Mono but only searched host font directories. On macOS without that font installed, OIT silently used SF Mono or Monaco, producing inconsistent typography between development machines and packaged builds.

## Problem

The intended UI font was not part of the application bundle or Linux install tree. A clean system therefore could not render the GUI with the selected typeface, and distributing the font without its own license would be incomplete.

## Change

JetBrains Mono 2.304 Regular is now stored under `assets/fonts`, loaded before system font candidates, copied into the macOS application resources, and installed under the OIT data directory on Linux. The upstream SIL Open Font License 1.1 is included in source and packaged distributions, with attribution recorded in `NOTICE`.

## Why this approach

Bundling one pinned font file makes rendering deterministic without adding a runtime package dependency. Existing system font candidates remain as graceful fallbacks if an installation is damaged or customized.

## Alternatives considered

Requiring users to install JetBrains Mono would keep the repository smaller but would preserve the current platform inconsistency. Using an ImGui sample font would avoid a new asset but would not match the established OIT typography.

## Technical debt avoided or accepted

The font version is pinned and licensed locally, avoiding an untracked network dependency at runtime. The repository accepts roughly 274 KB of binary data to keep the GUI self-contained.

## Validation

- `file assets/fonts/JetBrainsMono-Regular.ttf`
- `shasum -a 256 assets/fonts/JetBrainsMono-Regular.ttf third_party/licenses/JetBrainsMono-OFL.txt`
- `cmake -S . -B build-macos`
- `cmake --build build-macos --target oit-gui`
- Verified both font and license under `build-macos/oit-gui.app/Contents/Resources`.
- `ctest --test-dir build-macos --output-on-failure`
- `git diff --check`

## Rollback notes

Revert this commit to return to host font discovery and the previous macOS system-font fallback. No persisted configuration or data migration is involved.

## Files touched

- `assets/fonts/JetBrainsMono-Regular.ttf`
- `third_party/licenses/JetBrainsMono-OFL.txt`
- `src/gui/GuiApp.cpp`
- `CMakeLists.txt`
- `NOTICE`
- `README.md`
