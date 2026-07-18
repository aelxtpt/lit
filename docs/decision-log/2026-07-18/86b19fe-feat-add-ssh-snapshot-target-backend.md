# feat: add ssh snapshot target backend

Commit anchor: `86b19fe`
Date: 2026-07-18

## Context

OIT already had local Linux and macOS `TargetBackend` implementations, and the
CLI could attach to a Linux host by executing the remote terminal UI over SSH.
That SSH path did not feed the shared target abstraction and therefore could not
be used naturally by the GUI or by local rendering.

## Problem

The remote attach path needed to become a real target backend. Without that, a
macOS host could run `oitctl --ssh`, but it was only delegating display to the
remote process rather than sampling a remote Linux target into the local model.

## Change

Added `SshTargetBackend`, which runs `ssh <target> <remote-oitctl> --once
--snapshot-wire-v1 --processes 0`, parses the returned snapshot wire payload,
and exposes it as a `SystemSnapshot`. `TargetFactory` can now create SSH Linux
targets, and `App` uses that backend for `--ssh`/`--target ssh://...` instead of
the old terminal delegation path. CLI sampling errors are caught and reported as
normal command failures. README and the feature map now describe structured SSH
snapshot monitoring.

## Why this approach

This keeps local and remote monitoring behind the same virtual backend interface
and uses the new model-level snapshot protocol instead of scraping text. The SSH
runner is injectable, so tests can cover command construction, parsing, and
failure handling without requiring a live remote host.

## Alternatives considered

One option was to keep the old delegation until action forwarding was also
implemented. That would delay GUI-compatible remote monitoring. Another option
was to open a long-lived SSH session immediately, but one-shot sampling matches
the current backend API and is simpler to validate before optimizing connection
reuse.

## Technical debt avoided or accepted

Avoided debt: remote monitoring no longer bypasses `TargetBackend`. Accepted
debt: SSH targets currently support structured snapshot monitoring only; process
details, service details, and administrative actions still need remote command
protocols before they can be exposed safely.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The invalid-host SSH smoke intentionally exits with code 1 and confirms the CLI
now reports a controlled remote snapshot error instead of aborting.

## Rollback notes

Revert this commit to restore the previous SSH behavior where `oitctl --ssh`
delegates rendering to the remote `oitctl` process.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/app/App.cpp`
- `src/target/SshTargetBackend.*`
- `src/target/TargetFactory.*`
- `tests/unit/test_main.cpp`
- `tests/unit/test_ssh_target_backend.cpp`
