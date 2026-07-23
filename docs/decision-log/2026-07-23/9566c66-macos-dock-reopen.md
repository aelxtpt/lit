# macOS Dock Reopen Handler

**Commit:** `9566c66`
**Date:** 2026-07-23

## Problem

Clicking the OIT dock icon on macOS never restored or raised the GUI window. On Linux the taskbar icon always raises the window — macOS was missing the same behavior.

Root cause: the app never installed an `NSApplicationDelegate` that handles `applicationShouldHandleReopen:hasVisibleWindows:`. When macOS sends this message on a dock click, SDL3's internal delegate returns `YES` but doesn't activate or restore windows. When the window was hidden via menu-bar mode (`NSApplicationActivationPolicyAccessory`), macOS doesn't even send the reopen message to accessory-policy apps.

## Change

Three files modified:

- **`src/platform/macos/MacApplication.hpp`** — Added `MacDockReopenCallback` type alias (`std::function<void()>`) and `set_macos_dock_reopen_handler()` declaration.

- **`src/platform/macos/MacApplication.mm`** — Three additions:
  - `g_dock_reopen_handler` static variable
  - `OITAppDelegate` class that wraps SDL3's existing delegate. It intercepts `applicationShouldHandleReopen:hasVisibleWindows:`, calls the registered handler, and forwards all other delegate messages via `respondsToSelector:` / `methodSignatureForSelector:` / `forwardInvocation:`.
  - `configure_macos_application()` now installs the wrapping delegate in **all** modes (not just the elevated GUI path), then proceeds with elevated-specific setup if applicable.

- **`src/gui/GuiApp.cpp`** — In `GuiState::run()`, a capturing lambda is registered after `SDL_ShowWindow()` that calls `set_macos_application_background_mode(false)`, `SDL_RestoreWindow()`, `SDL_ShowWindow()`, `SDL_RaiseWindow()`. The handler is cleared during cleanup before `SDL_DestroyWindow()`.

## Why `std::function` instead of plain function pointer

The callback needs to capture the `SDL_Window*` local variable in `GuiState::run()`. A `void (*)()` function pointer can't hold a capture — `std::function<void()>` supports it directly and the allocation cost is irrelevant (called at most once per dock click).

## Why wrapping instead of replacing SDL3's delegate

SDL3's Cocoa driver manages its own delegate internally and may use it for other lifecycle events. Replacing it outright could break SDL window management. Wrapping via `OITAppDelegate` preserves all existing SDL delegate behavior and only intercepts the reopen selector.

## Edge cases

- **No SDL delegate yet** — `[application delegate]` returns nil; `OITAppDelegate` wraps nil safely, forwarding passes through to `super` (no crash).
- **No handler registered** — `g_dock_reopen_handler` is empty (`operator bool()` returns false); delegate returns `YES` (default macOS behavior, matching SDL3's default).
- **Window already visible** — `set_macos_application_background_mode(false)` is idempotent when already Regular policy; restore/show/raise are idempotent.
- **Elevated GUI proxy child** — Delegate is installed in the child process too, but the child uses `Accessory` policy so no dock icon exists to click — harmless.
- **App shutdown race** — Handler is cleared before `SDL_DestroyWindow()`, so no dangling window pointer.

## Validation

- Project builds with zero new warnings (`cmake --build build-macos -j4`).
- Pre-existing warnings are all in Vulkan/ImGui code (sign conversion, format specifiers) — unchanged.

## Rollback

```bash
git revert 9566c66
```

Or simply don't call `set_macos_dock_reopen_handler()` — the delegate remains installed but the handler is a no-op when null.
