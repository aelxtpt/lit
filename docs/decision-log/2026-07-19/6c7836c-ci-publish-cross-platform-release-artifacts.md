# ci: publish cross-platform release artifacts

Commit anchor: `6c7836c`
Date: 2026-07-19

## Context

OIT needs repository releases that provide installable packages for supported
macOS and Linux environments instead of requiring users to build from source.

## Problem

There was no repeatable CI path to build, validate, checksum, and publish DMG,
DEB, RPM, AppImage, or portable Linux archive artifacts.

## Change

A GitHub Actions workflow builds DMGs on Apple Silicon and Intel runners, DEB,
AppImage, and TGZ artifacts on Ubuntu, and an RPM in Fedora. Each job installs
and inspects its package before upload. Version tags are checked against the
CMake project version, and successful tag builds publish all files plus
`SHA256SUMS` to a GitHub Release. Manual runs retain artifacts without publishing
a release.

## Why this approach

Native or distribution-specific runners exercise each package with its expected
toolchain. The publish job only runs after every build succeeds, keeping partial
releases from being created.

## Alternatives considered

A single Ubuntu job could build most Linux formats, but would not verify RPM
dependencies in Fedora. Cross-compiling macOS packages from Linux was rejected
because bundle fixup, code signing, and DMG creation require Apple tooling.

## Technical debt avoided or accepted

Actions use maintained major release channels, while `linuxdeploy` is pinned to
a named release. Developer ID signing, notarization, and package signing are
intentionally not included until repository secrets and signing identities are
available.

## Validation

- Parsed the workflow as YAML.
- Ran actionlint 1.7.12 successfully.
- Ran `bash -n` for the release and packaging scripts.
- Verified the version guard accepts `v0.1.0` and rejects a mismatched tag.
- Reused the locally validated macOS build, tests, and DMG packaging path.
- Linux jobs could not be executed locally because the existing Colima VM did
  not start; each package has installation and inspection checks in CI.

## Rollback notes

Revert this commit to remove automated artifacts and releases. Existing release
files are not modified unless a matching tag workflow completes successfully.

## Files touched

- `.github/workflows/release.yml`
- `README.md`
- `packaging/verify-release-version.sh`
