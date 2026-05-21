# LIT Feature Map

## Implemented in the current foundation

- Process list from `/proc`, including PID, PPID, user, state, command, exe, cwd,
  memory, I/O counters, FD count, thread count, priority, nice, and kernel-thread
  detection.
- Process details model for threads, file descriptors, memory maps, environment,
  credentials, namespaces, cgroups, and sockets.
- Process actions: terminate, kill, suspend, resume, nice, and CPU affinity.
- Performance snapshot from `/proc` and `/sys`: CPU, load, memory, PSI memory,
  disks, network interfaces, uptime, distro, kernel, GPUs, and hwmon sensors.
- Network connections from `/proc/net/{tcp,tcp6,udp,udp6}` with socket inode to
  PID/process owner mapping.
- systemd unit inventory and action wrappers.
- Startup inventory from XDG autostart, enabled systemd unit files, and reboot
  cron entries.
- Console UI shell with table rendering, JSON output, watch mode, and filters to
  skip heavy collectors.
- Dear ImGui + SDL3 + Vulkan GUI executable with dockable windows for processes,
  performance, services, startup entries, connections, system information, and
  settings.
- ImPlot system history for CPU and memory usage.
- Disk workspace with devices, mounts, manual usage analysis, largest-items
  ranking, expandable usage tree, top process I/O, and safe maintenance actions.
- GUI process controls for terminate, kill, suspend, and resume with confirmation
  modals.
- Global Events tab with action history, timestamps, filtering, copy, and export.
- eBPF collector integration with CO-RE sources for network, process, and disk
  probes when libbpf, bpftool, clang, and kernel BTF are available, with a
  graceful fallback otherwise.
- Install metadata for desktop launchers, scalable icons, AppStream, Polkit,
  CPack TGZ/RPM/DEB metadata, and an AppImage/AppDir helper.
- Unit tests for the fragile parsers and severity scoring.

## Roadmap

- Full GUI polish: saved docking layouts, icon font labels, table sorting
  callbacks, movable/resizable advanced modals, theme editor, and tray graphs.
- Broader libbpf collector coverage for the `src/bpf/*.bpf.c` probes.
- Stable row reservation, grouped process tree, persisted column layout, context
  menu customization, compact vertical monitor widget, and keyboard navigation.
- Native packaging refinements such as distro-specific dependency metadata,
  release signing, and CI-built AppImage, `.deb`, and `.rpm` artifacts.
