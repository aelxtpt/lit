# feat: add snapshot wire protocol

Commit anchor: `d7b0823`
Date: 2026-07-18

## Context

Remote Linux attach currently works by delegating the terminal UI to
`ssh remote oitctl`. That helps the CLI, but it bypasses `TargetBackend` and
does not give the macOS GUI a structured snapshot to render.

## Problem

A real remote target backend needs a stable, parseable process-to-process format
for `SystemSnapshot`. The existing user-facing JSON renderer only contains a
small process summary and would require either a broader JSON schema plus parser
or a new internal transport format.

## Change

Added `SnapshotWire`, an internal tab-delimited snapshot protocol with escaping,
writer, parser, and round-trip tests. The CLI now accepts `--snapshot-wire-v1`
and `RemoteRunner` propagates it over SSH. The protocol carries performance,
memory, CPU, disk, mount, network, sensor, GPU, BPF, process, service, startup,
connection, and process-event rows.

## Why this approach

The format is intentionally simple to parse with the C++ standard library and
keeps the remote transport close to the existing `SystemSnapshot` model. This
avoids adding a dependency or building a large general JSON parser while still
creating a clean seam for a future `SshTargetBackend`.

## Alternatives considered

One option was to extend `--json` into a full machine protocol. That would be
more familiar externally, but parsing nested JSON safely without a dependency
would be more code than the transport itself. Another option was to let the GUI
keep scraping terminal output, which would be brittle and would not fit the
target abstraction.

## Technical debt avoided or accepted

Avoided debt: remote attach now has a structured model-level transport instead
of UI text scraping. Accepted debt: this commit adds the protocol and CLI flag
but does not yet replace the SSH CLI delegation with a `TargetBackend`
implementation.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 2 --no-services --no-startup --no-connections | head -40`
- `git diff --check`
- source line count check for `src` and `tests`

## Rollback notes

Revert this commit to remove the internal wire format and return SSH execution
to terminal/JSON delegation only.

## Files touched

- `CMakeLists.txt`
- `src/app/App.cpp`
- `src/app/Command.*`
- `src/app/RemoteRunner.cpp`
- `src/model/SnapshotWire.*`
- `tests/unit/test_command.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_snapshot_wire.cpp`
