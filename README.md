# OIT

OS Internals Toolkit is a native desktop and CLI tool for inspecting and
managing operating-system internals across supported target OS backends.

OIT is written in C++23. The GUI uses Dear ImGui with SDL3 and Vulkan where the
GUI target is available.

## Screenshots

<table>
  <tr>
    <td><img src="screenshots/oit-processes.png" alt="Processes tab" width="400"></td>
    <td><img src="screenshots/oit-performance.png" alt="Performance overview" width="400"></td>
  </tr>
  <tr>
    <td align="center"><em>Processes &mdash; process table with CPU, memory, I/O</em></td>
    <td align="center"><em>Performance &mdash; system overview, CPU, memory, disk, GPU</em></td>
  </tr>
  <tr>
    <td><img src="screenshots/oit-network.png" alt="Network connections" width="400"></td>
    <td></td>
  </tr>
  <tr>
    <td align="center"><em>Network &mdash; connection inventory with process ownership</em></td>
    <td></td>
  </tr>
</table>

## Current Platform Status

- Linux: local backend with process, performance, systemd, startup, network,
  disk, sensor, GPU, action, and optional eBPF collectors.
- macOS: local backend foundation with processes, process/thread/memory-map
  details, environment inspection when permitted, process signals, priority
  changes, performance, launchd inventory and safe
  start/stop/restart/enable/disable actions, startup plist inventory and
  launchd enable/disable actions, validated plist editing for editable startup
  entries, mounts, IOKit block-storage disk statistics with derived throughput
  and busy estimates, network interfaces, socket inventory, and IOKit GPU
  inventory/utilization, power-source
  temperature sensors when exposed, system thermal warning level, plus
  filesystem sync for disk actions.
  Linux-only
  concepts such as cgroup freezer, Linux eBPF collectors, and Linux-style CPU
  affinity are reported as unsupported capabilities.

## Features

- Process table with CPU, memory, I/O, network, file descriptor, user, and tree
  views where supported by the target OS.
- Process actions for terminate, kill, suspend, resume, priority, and supported
  platform-specific controls.
- System overview with CPU, memory, load, uptime, kernel, OS release, sensors,
  GPUs, disks, and network interfaces where supported.
- Service inventory and actions through systemd on Linux and launchd on macOS.
- Startup inventory for XDG autostart, systemd startup units, cron reboot
  entries, and macOS LaunchAgent/LaunchDaemon plists.
- Network connection inventory with process ownership where supported.
- Native macOS menu bar monitors for CPU, memory, GPU, and network telemetry,
  following either the local Mac or the current SSH Linux target.
- Disk workspace with mounts, devices, process I/O, manual usage analysis, and
  expandable largest-item trees where supported. Disk actions are platform
  specific; macOS supports filesystem sync and reports Linux-only actions as
  unsupported.
- Global events tab with action history, timestamps, status, copy, and export.
- Optional Linux eBPF collectors when libbpf, bpftool, clang, and kernel BTF are
  available.

## Requirements

- Linux with `/proc` and `/sys`, or macOS with the Command Line Tools SDK.
- CMake 3.24 or newer.
- A C++23 compiler.
- Ninja, recommended.
- pkg-config on Linux.
- SDL3 and Vulkan development packages for the GUI. On macOS this usually means
  SDL3 plus a Vulkan SDK or MoltenVK installation discoverable by CMake.
- systemd and libudev development packages on Linux for richer integration.
- libbpf, clang, bpftool, and kernel BTF for Linux eBPF collectors.
- Polkit on Linux for privileged GUI launch and administrative actions.

Dear ImGui and ImPlot are vendored as Git submodules under `third_party/`.
The GUI bundles JetBrains Mono 2.304 under the SIL Open Font License 1.1 so its
typography is consistent across supported platforms.

## Build

```sh
git clone --recurse-submodules https://github.com/aelxtpt/oit.git
cd oit
CCACHE_DISABLE=1 cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
CCACHE_DISABLE=1 cmake --build build
CCACHE_DISABLE=1 ctest --test-dir build --output-on-failure
```

`CCACHE_DISABLE=1` is only needed on systems where the default compiler path is a
ccache wrapper without write access to its temporary directory.

## Run

```sh
./build/oitctl --once
./build/oitctl --once --json
```

Attach to a Linux host that already has `oitctl` available over SSH:

```sh
./build/oitctl --ssh user@linux-host --watch
./build/oitctl --target ssh://user@linux-host --once --json --processes 20
```

Use `--remote-oitctl /path/to/oitctl` when the command is not in the remote
login path. The local OIT process samples the remote host through OIT's internal
snapshot protocol and renders it locally. Deep remote process and service
details use dedicated detail protocols, with snapshot-derived fallback for older
remote binaries. GUI process, service, systemd override, startup, and disk
actions are transported to the remote `oitctl` and run against the Linux backend
there. This works from macOS hosts as long as the remote Linux host has a
compatible `oitctl`.

On GUI builds:

```sh
./build/oit-gui
./build/oit-gui --target ssh://user@linux-host
```

The GUI starts as the current user. For a local target, choose
`OIT > Run as Administrator...` to relaunch after native authentication: Polkit
on Linux or the macOS administrator prompt. The menu and top status line show
when the local session is elevated. Running as a standard user still works, but
restricted fields and system-wide actions may be unavailable.

For SSH GUI targets, use `--remote-oitctl /path/to/oitctl` when the remote
binary is not in the login path. Local elevation is intentionally unavailable
for SSH targets because remote privileges come from the SSH identity and the
remote host's authorization policy.

## Privileges

Some features need administrator access:

- Reading restricted process metadata.
- Killing, suspending, resuming, or reprioritizing processes owned by other
  users.
- Managing system services.
- Editing system startup entries.
- Accessing Linux eBPF collectors.

OIT degrades gracefully when it cannot access privileged data.

Remote SSH targets provide structured telemetry, including processes,
performance, disks, connections, sensors, GPUs, eBPF snapshot data, deep process
and service details. Process, service, startup, and disk actions run on the
remote Linux host through its `oitctl`; systemd override writes and startup-entry
saves are sent over SSH stdin. They require the same remote privileges and a
compatible OIT version on that host.

## Packaging

Install into a staging prefix:

```sh
CCACHE_DISABLE=1 cmake -S . -B build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr
CCACHE_DISABLE=1 cmake --build build-release
cmake --install build-release --prefix /tmp/oit-root
```

Build packages with CPack:

```sh
cpack --config build-release/CPackConfig.cmake
cpack --config build-release/CPackConfig.cmake -G RPM
cpack --config build-release/CPackConfig.cmake -G DEB
```

On macOS, the default CPack generators emit TGZ and ZIP archives for the CLI
install tree. When the optional GUI dependencies are present and `oit-gui.app`
is built, create the distributable DMG with:

```sh
cpack --config build-release/CPackConfig.cmake -G TGZ
cpack --config build-release/CPackConfig.cmake -G ZIP
BUILD_DIR=build-release OUTPUT_DIR=dist packaging/make-dmg.sh
```

The DMG helper bundles SDL3, the Vulkan loader, and MoltenVK, ad-hoc signs the
application, and creates the standard `OIT.app` plus `Applications` layout.

On Fedora, build and install the RPM with:

```sh
CCACHE_DISABLE=1 cmake -S . -B build-release -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_CXX_COMPILER=/usr/bin/g++
CCACHE_DISABLE=1 cmake --build build-release
cpack --config build-release/CPackConfig.cmake -G RPM -B dist
sudo dnf install ./dist/oit-0.1.0-Linux.rpm
```

An AppDir/AppImage helper is available:

```sh
packaging/make-appimage.sh
```

If `linuxdeploy` is installed, the helper emits an AppImage. Otherwise it leaves
a populated AppDir under `build-appimage/AppDir`.

Tags matching the CMake project version, such as `v0.1.0`, trigger
`.github/workflows/release.yml`. The workflow builds macOS arm64/Intel DMGs,
DEB, RPM, AppImage, and Linux TGZ packages, validates each format, generates
`SHA256SUMS`, and publishes the files to the corresponding GitHub Release.
Running the workflow manually builds and retains the artifacts without creating
a release.

## Configuration

Runtime preferences are stored under the user's configuration directory:

```text
~/.config/oit/config.toml
```

The configuration stores window size, active tab, refresh interval, process
view, startup view, network view, and related UI preferences. On macOS, enable
the independent CPU, Memory, GPU, and Network menu bar items under `Settings >
macOS menu bar`. They are disabled by default. `Keep running when window closes`
is enabled by default and takes effect only while at least one menu bar item is
visible.

## Development

Useful local checks:

```sh
git submodule update --init --recursive
git diff --check
CCACHE_DISABLE=1 cmake -S . -B build -G Ninja
CCACHE_DISABLE=1 cmake --build build
CCACHE_DISABLE=1 ctest --test-dir build --output-on-failure
```

Do not commit generated build directories, local runtime files, CPack artifacts,
or temporary disk I/O test files.

### eBPF collectors (Linux only)

Pre-built OIT Linux packages are distributed without eBPF support. To build OIT
with eBPF process, network, and disk I/O collectors, compile on your own machine
with the required dependencies:

- `libbpf-dev` (Debian/Ubuntu) or `libbpf-devel` (Fedora)
- `clang` (for BPF bytecode compilation)
- `bpftool` (for BTF dump and skeleton generation)
- Linux kernel with BTF support (`/sys/kernel/btf/vmlinux`)

Then configure with `cmake` as usual — the build system detects the dependencies
and enables BPF skeleton generation automatically.

## License

OIT is released under the MIT License. See `LICENSE`.
