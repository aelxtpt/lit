# docs: switch project license to apache 2.0

Commit anchor: `bfbf218`
Date: 2026-07-18

## Context

OIT was previously marked as MIT-licensed. Alex decided to keep the project open
source while switching to Apache License 2.0 for stronger patent and trademark
language.

## Problem

The repository had license metadata in multiple places: the root `LICENSE`,
README, CPack RPM metadata, and AppStream metadata. Leaving any of them on MIT
would make package consumers and GitHub readers see inconsistent license terms.

## Change

Replaced the root `LICENSE` with Apache License 2.0, added a small `NOTICE` file
for project attribution, updated README license wording, changed RPM and
AppStream metadata to `Apache-2.0`, and configured CPack to use the root license
file.

## Why this approach

Apache 2.0 is OSI-approved, permissive, commercially usable, and widely accepted
by companies. The `NOTICE` file preserves attribution without adding
non-open-source restrictions.

## Alternatives considered

Keeping MIT would be simpler but would not add Apache 2.0's explicit patent
grant or trademark boundary. GPL or AGPL would force derivatives to remain open
source, but Alex chose Apache 2.0 after discussing the tradeoffs.

## Technical debt avoided or accepted

The change keeps license metadata aligned across source, packages, and AppStream.
It does not add source-file headers yet; that can be done later if the project
wants per-file boilerplate.

## Validation

- `rg "MIT|Apache-2.0|Apache License|Copyright 2026" -n LICENSE NOTICE README.md CMakeLists.txt packaging docs --glob '!docs/decision-log/**'`
- `cmake -S . -B build-macos`
- `xmllint --noout packaging/io.github.aelxtpt.oit.metainfo.xml`
- `git diff --check`
- `ctest --test-dir build-macos --output-on-failure`

## Rollback notes

Revert this commit to restore the previous MIT license text and package
metadata. Remove `NOTICE` if returning to the old MIT-only layout.

## Files touched

- `LICENSE`
- `NOTICE`
- `README.md`
- `CMakeLists.txt`
- `packaging/io.github.aelxtpt.oit.metainfo.xml`
