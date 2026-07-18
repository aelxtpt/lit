# feat: add gui administrator relaunch

Commit anchor: `ebe2506`
Date: 2026-07-18

## Context

OIT needs standard-user startup on both supported desktop platforms while still offering access to restricted local process, service, startup, and kernel data when the user explicitly requests it. The Linux GUI previously attempted Polkit elevation automatically before showing its window, and macOS had no equivalent path.

## Problem

Automatic elevation made ordinary monitoring start with an authentication prompt, provided no in-app privilege control, and behaved differently on macOS. The GUI also needed to distinguish local privilege escalation from SSH authorization on a remote Linux target.

## Change

The GUI now starts with the current user's privileges and exposes `OIT > Run as Administrator...` for local targets. A confirmation explains the process-wide elevation before the GUI shuts down cleanly and replaces itself with a native authenticated launcher: Polkit on Linux and an administrator AppleScript prompt on macOS. The status line and menu report the active privilege state. SSH targets show that their permissions are controlled remotely and cannot invoke local elevation.

Executable-path and effective-user checks moved into `core/Process`, while platform command assembly and relaunch behavior live in `gui/GuiPrivileges`. Unit tests cover privilege detection, executable resolution, and native command construction.

## Why this approach

Replacing the process after stopping render and sampling workers avoids duplicate collectors and keeps all existing backend APIs unchanged. It also reuses the installed Polkit policy on Linux and the built-in macOS authorization UI without introducing a daemon or persistent privileged component.

## Alternatives considered

A separately installed privileged helper would keep the GUI unprivileged and offer a tighter security boundary, but it requires an authenticated IPC protocol, helper lifecycle management, code signing integration on macOS, and per-action authorization. Per-action elevation remains available in some Linux backends, but it cannot expose all restricted telemetry to the running sampler.

## Technical debt avoided or accepted

Argument handling avoids interpolating the executable path directly into AppleScript and uses AppleScript's `quoted form` before invoking the shell. Local elevation is disabled for SSH targets so root execution cannot accidentally change SSH key and configuration resolution. The accepted tradeoff is that the complete local GUI runs with administrator privileges until it exits; the confirmation and active-state labels make that boundary visible.

## Validation

- `cmake -S . -B build-macos`
- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `/usr/bin/osascript -e 'on run argv' -e 'return item 1 of argv' -e 'end run' -- '/Applications/OIT Test.app/Contents/MacOS/oit-gui'`
- Opened `build-macos/oit-gui.app` and visually verified JetBrains Mono, the OIT menu, standard-user status, and the administrator confirmation modal without triggering authentication.
- `git diff --check`

The Linux Polkit branch was reviewed against the existing policy and command flow but was not runtime-tested on this macOS host.

## Rollback notes

Revert this commit to restore automatic Linux elevation and remove the macOS elevation option. No configuration migration or persisted privilege state is involved.

## Files touched

- `src/core/Process.cpp`
- `src/core/Process.hpp`
- `src/gui/GuiPrivileges.cpp`
- `src/gui/GuiPrivileges.hpp`
- `src/gui/GuiApp.cpp`
- `src/gui/sections/GuiStateModals.inc`
- `src/gui/sections/GuiStateProcesses.inc`
- `tests/unit/test_gui_privileges.cpp`
- `tests/unit/test_main.cpp`
- `CMakeLists.txt`
- `README.md`
