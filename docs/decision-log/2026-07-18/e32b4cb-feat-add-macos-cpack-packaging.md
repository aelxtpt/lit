# feat: add macos cpack packaging

Commit anchor: `e32b4cb`
Date: 2026-07-18

## Context

OIT already had Linux install metadata and generic CPack setup, but macOS was
still documented as having no packaging support. The macOS backend and CLI now
build locally, so packaging needed to stop being Linux-only.

## Problem

Using the same unqualified CPack defaults on macOS produced less intentional
package names and did not describe which generators were expected. The optional
GUI target also needed bundle metadata before a future macOS GUI dependency setup
could produce an `.app`/DMG package.

## Change

Added macOS-specific CPack configuration for TGZ and ZIP packages named with the
macOS platform and processor. When the optional GUI target is buildable, CMake
now marks `oit-gui` as a macOS bundle and enables the DragNDrop DMG generator.
Linux DEB/RPM metadata is now scoped to Linux builds, and README/feature docs
describe the macOS packaging path.

## Why this approach

TGZ and ZIP validate the CLI install tree on the current macOS checkout without
requiring GUI dependencies. The bundle/DragNDrop branch is gated on the GUI
target actually being available, so CPack does not promise a DMG when SDL3,
Vulkan, ImGui, or ImPlot are missing.

## Alternatives considered

One option was to add only a DMG generator. That would be awkward while the GUI
target is optional and unavailable in this checkout. Another option was to leave
macOS on the generic TGZ generator, but that would keep packaging support
implicit and undocumented.

## Technical debt avoided or accepted

Avoided debt: Linux RPM/DEB metadata no longer applies globally to non-Linux
builds. Accepted debt: the `.app` and DragNDrop path is configured but not fully
validated here because this checkout still lacks the GUI dependency/submodule
set needed to build `oit-gui.app`.

## Validation

- `cmake --build build-macos`
- `cpack --config build-macos/CPackConfig.cmake -G TGZ -B /private/tmp/oit-cpack-macos-tgz-validation`
- `cpack --config build-macos/CPackConfig.cmake -G ZIP -B /private/tmp/oit-cpack-macos-zip-validation`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The CPack validations generated
`/private/tmp/oit-cpack-macos-tgz-validation/oit-0.1.0-macOS-arm64.tar.gz` and
`/private/tmp/oit-cpack-macos-zip-validation/oit-0.1.0-macOS-arm64.zip`.

## Rollback notes

Revert this commit to return CPack to the previous generic TGZ configuration and
remove the macOS GUI bundle metadata.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
