# feat: add macos thermal warning sensor

Commit anchor: `e1484ba`
Date: 2026-07-18

## Context

OIT's macOS sensor provider reported power-source temperatures when IOPowerSources exposed them. The feature map still called out deeper macOS thermal telemetry as a parity gap.

## Problem

macOS does not expose stable public per-SoC Celsius sensors through the same kind of hwmon filesystem Linux uses. Adding private SMC scraping would be brittle, but the SDK does provide a public system thermal warning level through IOPM.

## Change

Added an IOPM thermal warning level sample to `MacSensorsProvider`. The value is reported as a generic sensor with `unit = "level"` instead of Celsius. Existing power-source temperature collection still runs afterward, and the provider preserves the thermal sample if power-source enumeration is unavailable. Unit tests cover the new sensor mapping.

## Why this approach

`IOPMGetThermalWarningLevel` is a public IOKit power-management API and fits the current macOS provider style. Reporting it as a level keeps the model honest while still exposing useful system thermal pressure telemetry.

## Alternatives considered

SMC or Apple Silicon private sensor scraping could provide richer Celsius values, but it would depend on private, hardware-specific behavior. Skipping thermal telemetry entirely would leave an available public signal unused.

## Technical debt avoided or accepted

This avoids introducing private API dependencies. It accepts that SoC and component-level temperature readings remain a known gap until a stable source is chosen.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 1 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 0 --no-services --no-startup --no-connections | rg "^OIT-SNAPSHOT-V1"`
- `git diff --check`
- `rg --files src tests | xargs wc -l | sort -nr | head -10`

Note: `./build-macos/oitctl --once --snapshot-wire-v1 --processes 0 --no-services --no-startup --no-connections | rg "^SENSOR"` produced no rows on this Mac, which is valid when the system has not published an IOPM thermal warning level.

## Rollback notes

Revert this commit to return macOS sensors to power-source temperature samples only.

## Files touched

- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacSensors.cpp`
- `src/platform/macos/MacSensors.hpp`
- `tests/unit/test_mac_sensors.cpp`
