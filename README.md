# LIT

Linux Internals Toolkit is a native Linux desktop tool for inspecting and
managing processes, services, startup entries, network activity, disk usage, and
system events.

LIT is written in C++23. The GUI uses Dear ImGui with SDL3 and Vulkan.

## Features

- Process table with CPU, memory, I/O, network, file descriptor, user, and tree
  views.
- Process actions for terminate, kill, suspend, resume, priority, and CPU
  affinity.
- System overview with CPU, memory, load, uptime, kernel, distro, sensors, GPUs,
  disks, and network interfaces.
- Systemd inventory and actions for system and user units.
- Startup inventory for XDG autostart, systemd startup units, and cron reboot
  entries.
- Network connection inventory with process ownership.
- Disk workspace with mounts, devices, process I/O, manual usage analysis, and
  expandable largest-item trees.
- Global events tab with action history, timestamps, status, copy, and export.
- Optional eBPF collectors when libbpf, bpftool, clang, and kernel BTF are
  available.
- Desktop packaging metadata for icons, AppStream, Polkit, CPack, and AppImage
  workflows.

## Requirements

- Linux with `/proc` and `/sys`.
- CMake 3.24 or newer.
- A C++23 compiler.
- Ninja, recommended.
- pkg-config.
- SDL3 and Vulkan development packages for the GUI.
- systemd and libudev development packages for richer system integration.
- libbpf, clang, bpftool, and kernel BTF for eBPF collectors.
- Polkit for privileged GUI launch and administrative actions.

Dear ImGui and ImPlot are vendored as Git submodules under `third_party/`.

## Build

```sh
git clone --recurse-submodules https://github.com/aelxtpt/lit.git
cd lit
CCACHE_DISABLE=1 cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
CCACHE_DISABLE=1 cmake --build build
CCACHE_DISABLE=1 ctest --test-dir build --output-on-failure
```

`CCACHE_DISABLE=1` is only needed on systems where the default compiler path is a
ccache wrapper without write access to its temporary directory.

## Run

```sh
./build/lit-gui
```

The GUI requests elevation with Polkit when needed. Running unprivileged still
works, but kernel-restricted fields and administrative actions may be
unavailable.

For development smoke tests without elevation:

```sh
LIT_NO_ELEVATE=1 ./build/lit-gui
```

## Privileges

Some features need administrator access:

- Reading restricted process metadata.
- Killing, suspending, resuming, or reprioritizing processes owned by other
  users.
- Managing system services.
- Editing system startup entries.
- Accessing eBPF collectors.

LIT degrades gracefully when it cannot access privileged data.

## Packaging

Install into a staging prefix:

```sh
CCACHE_DISABLE=1 cmake -S . -B build-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr
CCACHE_DISABLE=1 cmake --build build-release
cmake --install build-release --prefix /tmp/lit-root
```

Build packages with CPack:

```sh
cpack --config build-release/CPackConfig.cmake
cpack --config build-release/CPackConfig.cmake -G RPM
cpack --config build-release/CPackConfig.cmake -G DEB
```

On Fedora, build and install the RPM with:

```sh
CCACHE_DISABLE=1 cmake -S . -B build-release -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_CXX_COMPILER=/usr/bin/g++
CCACHE_DISABLE=1 cmake --build build-release
cpack --config build-release/CPackConfig.cmake -G RPM -B dist
sudo dnf install ./dist/lit-0.1.0-Linux.rpm
```

An AppDir/AppImage helper is available:

```sh
packaging/make-appimage.sh
```

If `linuxdeploy` is installed, the helper emits an AppImage. Otherwise it leaves
a populated AppDir under `build-appimage/AppDir`.

## Configuration

Runtime preferences are stored under the user's XDG configuration directory:

```text
~/.config/lit/config.toml
```

The configuration stores window size, active tab, refresh interval, process
view, startup view, network view, and related UI preferences.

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

## License

LIT is released under the MIT License. See `LICENSE`.
