# feat: add ssh attach for remote linux cli

Commit anchor: `c05d18f`
Date: 2026-07-18

## Context

OIT can now run locally on macOS, but the requested workflow also includes using
a macOS machine to attach to and monitor a Linux target remotely.

## Problem

The existing CLI always instantiated the local target backend. That made a macOS
host useful for local Darwin inspection, but it offered no path to reuse the
existing Linux collectors on a remote Linux machine.

## Change

`oitctl` now accepts `--ssh HOST` and `--target ssh://HOST`. When configured, the
CLI delegates to `ssh HOST oitctl` and forwards the current output mode,
process limit, refresh interval for watch mode, and collection-skip flags. A
`--remote-oitctl PATH` option supports hosts where the remote binary is not in
the login path. `RemoteRunner` builds and executes the SSH argv without shelling
out through `std::system`, and command parser tests cover the new target forms
and remote argv construction.

## Why this approach

This is the smallest useful remote attach path: it lets macOS monitor Linux over
SSH immediately while preserving all Linux collection behavior on the Linux host.
It also avoids pretending that local Darwin APIs can collect Linux internals
directly.

## Alternatives considered

One option was to implement a full structured SSH `TargetBackend` immediately.
That requires a stable remote serialization protocol broader than the current
human/summary JSON output. Another option was to scrape `/proc` directly over
SSH from the macOS host, but that would duplicate the Linux backend and split
behavior between local and remote Linux paths.

## Technical debt avoided or accepted

Avoided debt: remote execution uses argv-based `fork`/`execvp` rather than a
single shell command string. Accepted debt: this first attach path is CLI
delegation and requires `oitctl` to exist on the remote Linux host. GUI remote
attach and a structured remote backend remain future work.

## Validation

- `cmake -S . -B build-macos -G Ninja -DCMAKE_BUILD_TYPE=Debug`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oitctl --help`
- `./build-macos/oitctl --ssh`
- `./build-macos/oitctl --target local --once --json --processes 1 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --processes 3`
- `git diff --check`

No live SSH connection was attempted in this validation; unit tests cover the
command construction path.

## Rollback notes

Revert this commit to remove the remote CLI flags and return `oitctl` to local
target execution only.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `src/app/App.cpp`
- `src/app/Command.hpp`
- `src/app/Command.cpp`
- `src/app/RemoteRunner.hpp`
- `src/app/RemoteRunner.cpp`
- `tests/unit/test_main.cpp`
- `tests/unit/test_command.cpp`
