# feat: add disk analysis progress and guidance

Commit anchor: `57099a0`
Date: 2026-08-02

## Context

The disk usage workspace could scan a selected mount and report its final
largest files and directories, but a long-running scan only displayed the mount
name. The maintenance toolbar also exposed `Sync`, `Trim SSDs`, and
`Drop Caches` without explaining their effects or platform boundaries.

## Problem

A recursive filesystem walk does not know its total work in advance, so the
existing entry counter could not produce an honest percentage. Users could not
tell which path was active, how far the scan had progressed, or cancel it from
the GUI. Maintenance labels alone were insufficient for informed use of
operations such as Linux `fstrim` and `drop_caches`.

## Change

`GuiDiskUsage` now optionally indexes the selected filesystem scope before the
detailed usage pass. The worker publishes a throttled, thread-safe progress
snapshot containing phase, current path, processed entries, and indexed total.
The GUI renders phase text, a progress bar, exact analysis percentage, entry
counts, current path, and cooperative cancellation. The global status line also
shows indexing, percentage, or finalization state.

Disk analysis and maintenance buttons now provide delayed, wrapped tooltips,
including when disabled. The text explains read-only scan boundaries, `sync`,
Linux SSD trim, Linux cache dropping, authorization needs, and expected side
effects.

## Why this approach

An indexing pass is the only reliable way to obtain a denominator without
guessing from used bytes, directory sizes, or a dynamically expanding queue.
The detailed scan remains the source of usage results, preserving hard-link,
device-boundary, permission, depth, and ranking behavior. Progress publication
is throttled to avoid taking the worker mutex for every entry.

## Alternatives considered

Estimating progress from filesystem-used bytes would be wrong for unreadable
paths, hard links, Btrfs subvolumes, APFS accounting, and nested mounts. A
processed-versus-discovered queue ratio can move backward as directories expand.
Both were rejected because a polished percentage should remain meaningful.

## Technical debt avoided or accepted

The progress contract is platform-neutral and testable outside ImGui. The
accepted cost is one extra metadata traversal whenever the GUI requests
measurable progress; direct callers that omit a callback retain the original
single-pass behavior. Indexing is explicitly shown as indeterminate because its
total is not yet known.

## Validation

- `cmake -S . -B build-macos`
- `cmake --build build-macos -j4`
- `ctest --test-dir build-macos --output-on-failure` (4/4 passed)
- Ran `build-macos/oit-gui.app` and started analysis of `/Volumes/data`.
- Confirmed indexing status, current-path updates, full-width progress bar,
  wrapped analysis tooltip, cooperative Cancel, and warning-colored cancellation.
- Unit tests cover phase order, indexed totals, completed entry counts, and
  cancellation during indexing.

The exact second-pass percentage was validated through the progress contract
tests; the live `/Volumes/data` scan was intentionally cancelled during indexing
instead of performing two complete traversals of the large development volume.

## Rollback notes

Revert this commit to restore single-pass GUI scans and the previous minimal
status text. Disk usage results and backend maintenance actions require no data
migration.

## Files touched

- `src/gui/GuiDiskUsage.hpp`
- `src/gui/GuiDiskUsage.cpp`
- `src/gui/GuiApp.cpp`
- `src/gui/sections/GuiStateDisks.inc`
- `src/gui/sections/GuiStateProcesses.inc`
- `tests/unit/test_gui_disk_usage.cpp`
- `README.md`
- `docs/FEATURES.md`
