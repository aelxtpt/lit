# feat: add macos gpu inventory

Commit anchor: `6fc9c73`
Date: 2026-07-18

## Context

The Linux backend already reports GPU samples from sysfs, while the macOS
backend left the GPU list empty and documented GPU telemetry as a parity gap.
The macOS GUI and snapshot wire model already know how to render and transport
`GpuSample` values.

## Problem

macOS users had no local GPU inventory or utilization signal in OIT, even on
machines where the driver exposes that data through IORegistry. Keeping this as
an empty collection understated the macOS backend's parity with Linux.

## Change

Added `MacGpuProvider`, isolated under `src/platform/macos`, which enumerates
IOKit `IOAccelerator` services and converts driver properties into `GpuSample`
records. It captures the model, vendor, driver bundle, current device
utilization, and driver-exposed system-memory usage. `LocalMacBackend` now
advertises GPU support and fills `performance.gpus`; the snapshot wire output
therefore carries macOS GPU rows. Unit tests cover vendor mapping, sample
construction, fallback device labels, and usage clamping.

## Why this approach

IOKit is the native source already visible on Apple Silicon and avoids shelling
out to `system_profiler` or parsing presentation text. Keeping CoreFoundation
and IORegistry handling in `MacGpu.*` preserves the existing platform isolation
instead of growing `MacBackend.cpp`.

## Alternatives considered

One option was to parse `system_profiler SPDisplaysDataType`. That is easier to
inspect manually but slower and less suitable for repeated sampling. Another was
to wait for a full IOReport/SMC collector; that would delay a useful inventory
and utilization slice that `IOAccelerator` already exposes safely.

## Technical debt avoided or accepted

Avoided debt: no macOS GPU logic was added to common or Linux code. Accepted
debt: deeper telemetry such as thermal sensors, richer IOReport counters, and
exact VRAM totals remain future work because macOS exposes them through
different lower-level channels depending on hardware and driver.

## Validation

- `cmake --build build-macos`
- `ctest --test-dir build-macos --output-on-failure`
- `./build-macos/oit-tests`
- `./build-macos/oitctl --once --json --processes 3 --no-services --no-startup --no-connections`
- `./build-macos/oitctl --once --snapshot-wire-v1 --processes 1 --no-services --no-startup --no-connections | rg "^GPU"`
- `./build-macos/oitctl --ssh definitely-invalid-oit-host --once --processes 1 --no-services --no-startup --no-connections`
- `git diff --check`
- source line count check for `src` and `tests`

The snapshot-wire smoke emitted a macOS GPU row for `Apple M4` with driver
`com.apple.AGXG16G`, confirming the backend sample flows through the existing
remote-capable transport.

## Rollback notes

Revert this commit to return macOS GPU support to an empty capability and remove
the IOKit/CoreFoundation framework link from the macOS build.

## Files touched

- `CMakeLists.txt`
- `README.md`
- `docs/FEATURES.md`
- `src/platform/macos/MacBackend.cpp`
- `src/platform/macos/MacGpu.*`
- `tests/unit/test_mac_gpu.cpp`
- `tests/unit/test_main.cpp`
