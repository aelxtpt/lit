# fix: stabilize macos gui interactions

Commit anchor: `9ede297`
Date: 2026-07-18

## Context

OIT now exposes its Linux monitoring workflows on macOS through native collectors and launchd integration. A full interactive audit was requested after selecting a service caused the GUI to abort.

## Problem

The selected-service panel closed an ImGui child directly while leaving the panel helper's style colors and variables on the stack. ImGui detected the imbalance on the next frame and aborted with `Missing PopStyleColor()`.

The same audit found that macOS connections could not be selected because the GUI treated socket inode zero as the sentinel for no selection. macOS collectors do not expose Linux socket inodes, so every row used that value. Process-property socket buttons also shared the same ImGui ID when their inodes were zero. Finally, launchd units exposed the systemd-only override editor.

## Change

The service panel now exits through `ui::end_panel()`, which balances the child, style-variable and style-color stacks. The override action remains visible but disabled for launchd units.

Connection selection now uses a stable composite key built from protocol, endpoints, state and ownership metadata. Dynamic transfer rates are excluded so a selected row survives refreshes. Socket action buttons use the row pointer as their ImGui ID, allowing multiple zero-inode rows to remain independently interactive.

Two unit tests cover stable and distinct selection keys for zero-inode macOS sockets.

## Why this approach

Keeping the panel helper as the single close path fixes the crash at its ownership boundary. A composite connection key preserves Linux inode data while providing a deterministic macOS fallback without changing snapshot or wire formats. This keeps the patch local to GUI state and avoids platform-specific branches in shared model types.

## Alternatives considered

Using the connection row index would break when refreshes reorder sockets. Adding a synthetic inode in the macOS collector would leak a UI concern into platform collection and could produce unstable values across snapshots. Treating the first zero-inode socket as selected would keep most macOS rows unusable.

Hiding the override button entirely was considered, but disabling it preserves a consistent service-detail layout while making the unsupported launchd action unambiguous.

## Technical debt avoided or accepted

The composite key cannot distinguish multiple macOS socket rows whose protocol, endpoints, state and ownership metadata are all identical. Those rows are observationally equivalent with the data currently available. If the collector later exposes a file descriptor or native socket identifier, it can be added to `SocketInfo` and the key.

## Validation

- Reproduced the original Services crash and captured ImGui's `Missing PopStyleColor()` assertion.
- Rebuilt and selected launchd services repeatedly; details and all six detail tabs remained stable.
- Traversed Processes, Performance, Disks, Services, Startup, Connections, Information, Events and Settings.
- Opened and canceled all process and service action confirmations without executing destructive actions.
- Exercised process properties, priority, affinity, administrator, startup, override and UI-scale modals.
- Tested filters, view modes, scope selectors, copy/export controls, preference save/reload and a read-only `/dev` usage analysis.
- Revalidated zero-inode TCP and Unix socket selection plus Process Properties `Focus` actions.
- `cmake --build build-macos --target oit-tests oit-gui -j 8`
- `ctest --test-dir build-macos --output-on-failure`
- `git diff --check`

## Rollback notes

Revert this commit to restore inode-only connection selection and the previous service-panel behavior. That rollback will also restore the Services crash and make macOS connection rows non-selectable.

## Files touched

- `src/gui/GuiConnectionSelection.hpp`
- `src/gui/GuiApp.cpp`
- `src/gui/sections/GuiStateConnectionsInfoSettings.inc`
- `src/gui/sections/GuiStateModals.inc`
- `src/gui/sections/GuiStateServicesStartup.inc`
- `tests/unit/test_gui_connection_selection.cpp`
- `tests/unit/test_main.cpp`
- `CMakeLists.txt`
