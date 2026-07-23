# chore: switch project license to MIT

Commit anchor: `ae74071`
Date: 2026-07-23

## Context

OIT was previously switched to Apache License 2.0 (commit `bfbf218`). MIT is simpler, widely compatible, and what the project originally started with. The Apache 2.0 patent and trademark clauses are not needed for this project.

## Problem

The repository had license metadata in multiple places: the root `LICENSE`, README, CPack RPM metadata, and AppStream metadata. Leaving any of them on Apache-2.0 would make package consumers and GitHub readers see inconsistent license terms.

## Change

Replaced the root `LICENSE` with the standard MIT text, updated README license wording, changed RPM and AppStream metadata from `Apache-2.0` to `MIT`, and kept the existing `NOTICE` file for JetBrains Mono attribution.

## Why this approach

MIT is OSI-approved, maximally permissive, and avoids the patent-grant and trademark-clause complexity of Apache 2.0. No source-file headers need changing — MIT does not require them.

## Alternatives considered

Keeping Apache 2.0 would retain the patent grant but adds complexity with no benefit for this project. GPL/AGPL would force derivatives to remain open source, which is unnecessary for a permissive system tool.

## Technical debt avoided or accepted

The change keeps license metadata aligned across source, packages, and AppStream. The `NOTICE` file remains for the JetBrains Mono font attribution.

## Validation

- `rg "Apache-2.0|Apache License" LICENSE NOTICE README.md CMakeLists.txt packaging docs --glob '!docs/decision-log/**'` — zero matches outside third_party
- `xmllint --noout packaging/io.github.aelxtpt.oit.metainfo.xml`
- `cmake -S . -B build-macos -G Ninja && cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`

## Rollback notes

Revert this commit to restore the previous Apache 2.0 license text and metadata.

## Files touched

- `LICENSE`
- `README.md`
- `CMakeLists.txt`
- `packaging/io.github.aelxtpt.oit.metainfo.xml`
