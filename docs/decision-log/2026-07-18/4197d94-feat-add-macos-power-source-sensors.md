# feat: add macos power source sensors

Commit anchor: `4197d94`
Date: 2026-07-18

## Context

OIT is gaining macOS parity with the existing Linux monitoring surface. The local macOS backend already reports CPU, memory, disks, network, launchd services, startup entries, and GPU inventory, but it still advertised no sensor support.

## Problem

The shared snapshot model can carry sensor samples, while the macOS backend had no implementation for any thermal sensor source. That left the macOS target with a visible gap even for public data that macOS may expose without privileged drivers.

## Change

Added a macOS sensors provider that reads power source descriptions through IOPowerSources and emits temperature samples when `kIOPSTemperatureKey` is present. The local macOS backend now advertises sensor capability and includes these samples in performance snapshots. Unit tests cover sample mapping, missing temperatures, absent power sources, and fallback labels.

## Why this approach

IOPowerSources is a public macOS API already available through the IOKit framework used by the macOS GPU provider. Keeping this as a small provider follows the existing platform-specific collector pattern and avoids coupling the backend to low-level CoreFoundation parsing details.

## Alternatives considered

Direct SMC, HID, or Apple Silicon thermal collectors would expose deeper SoC telemetry, but they are more hardware-specific and less stable as a first parity step. Leaving sensors disabled would keep the implementation simpler, but it would ignore safe data that macOS can already expose.

## Technical debt avoided or accepted

The change avoids introducing private SMC dependencies or a broad sensor abstraction before multiple macOS sources are proven useful. It accepts that many desktops may report zero sensor samples until deeper collectors are added, even though the capability is supported.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --processes 0 --no-services --no-startup --no-connections | rg "GPUs|sensors"`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 1 --no-services --no-startup --no-connections | rg "^(GPU|SENSOR)"`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

## Rollback notes

Revert this commit to remove the macOS sensor provider, unregister it from the build, and return the macOS backend to no sensor capability. The rest of the macOS backend and SSH target support are independent.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacSensors.cpp`
- `src/platform/macos/MacSensors.hpp`
- `tests/unit/test_mac_sensors.cpp`
- `tests/unit/test_main.cpp`
