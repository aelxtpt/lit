# OIT Feature Map

## Cross-Platform Foundation

- Target OS abstraction through virtual `TargetBackend` implementations.
- Local Linux backend backed by the existing `/proc`, `/sys`, systemd, netlink,
  startup, process-action, and eBPF collectors.
- Local macOS backend backed by Darwin APIs for processes, performance, launchd
  inventory, startup plist inventory, mounts, network interfaces, and socket
  ownership.
- Console UI shell with table rendering, JSON output, watch mode, and filters to
  skip heavier collectors.
- Capability model for platform-specific features that do not have equivalent
  semantics on every OS.
- SSH Linux target backend that samples a remote `oitctl` through OIT's internal
  snapshot wire protocol, renders the remote telemetry locally, transports deep
  remote process details through a dedicated process-details wire protocol, and
  transports remote process, service, startup, disk, and systemd override
  actions through internal commands.

## Linux Backend

- Process list from `/proc`, including PID, PPID, user, state, command, exe, cwd,
  memory, I/O counters, FD count, thread count, priority, nice, and kernel-thread
  detection.
- Process details model for threads, file descriptors, memory maps, environment,
  credentials, namespaces, cgroups, and sockets.
- Process actions: terminate, kill, suspend, resume, nice, CPU affinity, process
  groups, process trees, and cgroup freezer.
- Performance snapshot from `/proc` and `/sys`: CPU, load, memory, PSI memory,
  disks, network interfaces, uptime, distro, kernel, GPUs, and hwmon sensors.
- Network connections from `/proc/net/{tcp,tcp6,udp,udp6}` with socket inode to
  PID/process owner mapping.
- systemd unit inventory and action wrappers.
- Startup inventory from XDG autostart, enabled systemd unit files, and reboot
  cron entries.
- Dear ImGui + SDL3 + Vulkan GUI executable with dockable windows for processes,
  performance, services, startup entries, connections, system information, and
  settings.
- Disk workspace with devices, mounts, manual usage analysis, largest-items
  ranking, expandable usage tree, top process I/O, and safe maintenance actions.
- eBPF collector integration with CO-RE sources for network, process, and disk
  probes when libbpf, bpftool, clang, and kernel BTF are available, with a
  graceful fallback otherwise.

## macOS Backend

- Process list from `libproc`, including PID, PPID, user, state, executable path,
  memory, I/O counters, FD count, thread count, priority, nice, and
  system-process detection.
- Process details with parent/children, per-thread scheduler state, memory
  maps, vnode file descriptors, socket file descriptors, process credentials,
  environment, and cwd when permitted.
- Process actions: terminate, kill, stop, resume, process group signals, process
  tree signals, and nice/priority changes.
- Performance snapshot from Mach, `sysctl`, `getmntinfo`, and `getifaddrs`:
  CPU, load, memory, swap, mounts, IOKit block-storage disk statistics,
  derived disk throughput and busy estimates, network interfaces, uptime when
  permitted, OS version, and kernel version.
- GPU inventory and current utilization from IOKit `IOAccelerator`
  performance statistics when exposed by the driver.
- System thermal warning level through IOPM and power-source temperature sensors
  through IOPowerSources when the hardware reports them.
- Disk action support for filesystem sync; Linux-specific fstrim and
  drop-caches actions return explicit unsupported results.
- launchd user service inventory through `launchctl list`, with safe
  start/stop/restart/reload/enable/disable actions through `launchctl`.
- Startup inventory from system and user LaunchAgent/LaunchDaemon plist
  directories, with launchd enable/disable actions for plist labels and
  validated plist editing for editable startup entries.
- Socket inventory with process ownership through `libproc` fd inspection.

## Known Parity Gaps

- SSH remote Linux targets support structured snapshot monitoring, deep process
  details, basic service details, process/service/startup/disk actions, systemd
  service override writes, and startup-entry saves. Service journal detail still
  uses snapshot-derived context rather than a dedicated remote journal protocol.
- Linux eBPF, Linux cgroup freezer, Linux-style CPU affinity, fstrim, and
  drop-caches have no direct macOS equivalent and remain capability-gated or
  return explicit unsupported results.
- macOS SoC thermal sensors and deeper GPU telemetry require additional
  IOKit/SMC collectors.

## Packaging

- Linux install metadata for desktop launchers, scalable icons, AppStream,
  Polkit, CPack TGZ/RPM/DEB metadata, and an AppImage/AppDir helper.
- macOS CPack metadata for CLI TGZ/ZIP archives, with DragNDrop DMG packaging
  enabled when the optional GUI bundle target is available.
