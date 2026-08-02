# chore: bump version to 0.1.5

Commit anchor: `9c4984e`
Date: 2026-08-02

## Context

The disk analysis progress and maintenance guidance feature was completed after
the `v0.1.4` release. OIT release artifacts derive their version from the CMake
project metadata and the GitHub release pipeline validates that value against
the pushed tag.

## Problem

Tagging the new feature while the project still reported `0.1.4` would fail the
release version check and would produce packages with the previous version.

## Change

The CMake project version was advanced from `0.1.4` to `0.1.5`. This updates the
application bundle metadata, generated version file, package names, DMG volume,
and CPack package version through the existing single source of truth.

## Why this approach

A patch release matches the backward-compatible UI and observability changes
included since `v0.1.4`. Keeping the version in `CMakeLists.txt` avoids adding a
second release-version source.

## Alternatives considered

A minor release was unnecessary because the change does not introduce an
incompatible contract or a large new product surface. Reusing `0.1.4` was not
viable because published release versions must remain unique.

## Technical debt avoided or accepted

No new versioning mechanism was introduced. The release remains dependent on a
manual version bump before tagging, as required by the current workflow.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure` (4/4 passed)
- `packaging/verify-release-version.sh build-macos v0.1.5`

## Rollback notes

Delete the `v0.1.5` tag if it has not been published, then revert this commit to
restore the `0.1.4` project version. Published release tags should remain
immutable; follow them with a newer patch release instead.

## Files touched

- `CMakeLists.txt`
- `docs/decision-log/2026-08-02/9c4984e-chore-bump-version-to-0-1-5.md`
