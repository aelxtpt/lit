# feat: package portable macOS and Linux builds

Commit anchor: `eed029c`
Date: 2026-07-19

## Context

OIT needs release artifacts that users can install without reproducing the
development environment on macOS or Linux.

## Problem

The existing macOS DMG exposed the complete CPack install tree and retained
Homebrew runtime dependencies. Linux packaging also lacked deterministic
artifact names and a reliable SDL3 source for Ubuntu runners.

## Change

The macOS install now embeds and fixes up SDL3, the Vulkan loader, and MoltenVK,
sets the bundled Vulkan driver at startup, and ad-hoc signs the application. A
DMG helper stages only `OIT.app` and the `/Applications` link. Linux CPack and
AppImage metadata now produce predictable package names, and CMake can fetch a
pinned static SDL3 release when requested.

## Why this approach

The implementation keeps CMake as the source of install and package metadata.
Platform-specific behavior remains behind the existing macOS and Linux gates,
while scripts only orchestrate native packaging tools.

## Alternatives considered

Using CPack DragNDrop directly was retained as a developer option, but it could
not create the desired minimal DMG layout. Requiring SDL3 from Ubuntu packages
was rejected because the selected Ubuntu runner does not provide it.

## Technical debt avoided or accepted

Runtime libraries are discovered from the standard Homebrew prefixes, avoiding
hard-coded build-machine paths in the final app. The macOS bundle uses ad-hoc
signing; Developer ID signing and notarization remain release follow-up work.

## Validation

- Configured and built the regular macOS build.
- Ran all four CTest tests successfully.
- Configured and built with pinned SDL3 via `OIT_FETCH_SDL3=ON`.
- Created, mounted, and inspected both dynamic and static-SDL DMGs.
- Verified bundle code signatures and absence of Homebrew paths in the app
  executable.
- Ran `bash -n` on all packaging scripts.
- Linux package execution was not run locally because the available Colima VM
  could not start; the release workflow performs native DEB, RPM, and AppImage
  validation.

## Rollback notes

Revert this commit to restore direct CPack DMG packaging and the previous Linux
package naming. `OIT_FETCH_SDL3` is opt-in and can be disabled independently.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `cmake/Dependencies.cmake`
- `cmake/InstallMacBundle.cmake.in`
- `docs/FEATURES.md`
- `packaging/make-appimage.sh`
- `packaging/make-dmg.sh`
- `src/platform/macos/MacApplication.mm`
