#include "platform/macos/MacBackend.hpp"

#include "core/Severity.hpp"
#include "platform/macos/MacDisk.hpp"
#include "platform/macos/MacDiskActions.hpp"
#include "platform/macos/MacGpu.hpp"
#include "platform/macos/MacLaunchd.hpp"
#include "platform/macos/MacProcessDetails.hpp"
#include "platform/macos/MacSensors.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <ifaddrs.h>
#include <iterator>
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <mach/processor_info.h>
#include <map>
#include <net/if.h>
#include <net/if_dl.h>
#include <netinet/in.h>
#include <optional>
#include <pwd.h>
#include <signal.h>
#include <sstream>
#include <string_view>
#include <sys/mount.h>
#include <sys/proc.h>
#include <sys/proc_info.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/time.h>
#include <sys/utsname.h>
#include <thread>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lt
{

namespace
{

std::string trim(std::string value)
{
    auto const start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return {};
    }

    auto const end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::vector<std::string> split_ws(std::string_view input)
{
    std::istringstream stream{std::string(input)};
    std::vector<std::string> out;
    std::string value;

    while (stream >> value)
    {
        out.push_back(value);
    }

    return out;
}

std::vector<std::string> run_command_lines(std::string const& command)
{
    std::vector<std::string> lines;
    std::array<char, 4096> buffer{};
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr)
    {
        return lines;
    }

    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr)
    {
        lines.emplace_back(trim(buffer.data()));
    }

    (void)pclose(pipe);
    return lines;
}

std::string fixed_c_string(char const* value, std::size_t max_size)
{
    auto const* end = static_cast<char const*>(std::memchr(value, '\0', max_size));
    if (end == nullptr)
    {
        return std::string(value, max_size);
    }

    return std::string(value, static_cast<std::size_t>(end - value));
}

std::string sysctl_string(char const* name)
{
    std::size_t size = 0;
    if (sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size == 0)
    {
        return {};
    }

    std::string value(size, '\0');
    if (sysctlbyname(name, value.data(), &size, nullptr, 0) != 0)
    {
        return {};
    }

    while (!value.empty() && value.back() == '\0')
    {
        value.pop_back();
    }

    return value;
}

template <typename T>
std::optional<T> sysctl_value(char const* name)
{
    T value{};
    std::size_t size = sizeof(value);
    if (sysctlbyname(name, &value, &size, nullptr, 0) != 0 || size != sizeof(value))
    {
        return std::nullopt;
    }

    return value;
}

std::string host_name()
{
    std::array<char, 256> buffer{};
    if (gethostname(buffer.data(), buffer.size()) != 0)
    {
        return {};
    }

    return fixed_c_string(buffer.data(), buffer.size());
}

std::string macos_version()
{
    auto version = sysctl_string("kern.osproductversion");
    if (!version.empty())
    {
        return version;
    }

    return sysctl_string("kern.osrelease");
}

std::string user_name(uid_t uid)
{
    if (passwd const* user = getpwuid(uid))
    {
        return user->pw_name;
    }

    return std::to_string(uid);
}

std::string process_state(uint32_t state)
{
    switch (state)
    {
        case SIDL:
            return "creating";
        case SRUN:
            return "running";
        case SSLEEP:
            return "sleeping";
        case SSTOP:
            return "stopped";
        case SZOMB:
            return "zombie";
        default:
            return "unknown";
    }
}

std::optional<proc_bsdinfo> read_bsd_info(Pid pid)
{
    proc_bsdinfo info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, PROC_PIDTBSDINFO_SIZE);
    if (bytes != PROC_PIDTBSDINFO_SIZE)
    {
        return std::nullopt;
    }

    return info;
}

std::optional<proc_taskinfo> read_task_info(Pid pid)
{
    proc_taskinfo info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &info, PROC_PIDTASKINFO_SIZE);
    if (bytes != PROC_PIDTASKINFO_SIZE)
    {
        return std::nullopt;
    }

    return info;
}

std::string process_path(Pid pid)
{
    std::array<char, PROC_PIDPATHINFO_MAXSIZE> buffer{};
    int const bytes = proc_pidpath(pid, buffer.data(), static_cast<uint32_t>(buffer.size()));
    if (bytes <= 0)
    {
        return {};
    }

    return fixed_c_string(buffer.data(), static_cast<std::size_t>(bytes));
}

std::vector<Pid> all_pids()
{
    // proc_listallpids returns a PID COUNT (already divided by sizeof(int) in XNU).
    // Do NOT divide by sizeof(pid_t) — treat the return value as count directly.
    std::size_t capacity = 2048;
    std::vector<pid_t> pids;

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        pids.resize(capacity);
        int const bytes_buf = static_cast<int>(capacity * sizeof(pid_t));
        int const count = proc_listallpids(pids.data(), bytes_buf);
        if (count <= 0)
        {
            return {};
        }
        // If the returned count equals capacity, the buffer may have been
        // too small (TOCTOU between the first and second calls, or system
        // forks between our calls). Double and retry.
        if (static_cast<std::size_t>(count) >= capacity)
        {
            capacity *= 2;
            continue;
        }
        pids.resize(static_cast<std::size_t>(count));

        std::vector<Pid> out;
        out.reserve(pids.size());
        for (pid_t const pid : pids)
        {
            if (pid > 0)
            {
                out.push_back(static_cast<Pid>(pid));
            }
        }
        return out;
    }

    // Fallback: use whatever we have after exhausting retries
    pids.resize(capacity);
    int const bytes_buf = static_cast<int>(capacity * sizeof(pid_t));
    int const count = proc_listallpids(pids.data(), bytes_buf);
    if (count <= 0) return {};
    pids.resize(static_cast<std::size_t>(count));

    std::vector<Pid> out;
    out.reserve(pids.size());
    for (pid_t const pid : pids)
    {
        if (pid > 0)
        {
            out.push_back(static_cast<Pid>(pid));
        }
    }
    return out;
}

std::string mount_options(uint64_t flags)
{
    std::vector<std::string> options;
    if ((flags & MNT_RDONLY) != 0)
    {
        options.emplace_back("ro");
    }
    else
    {
        options.emplace_back("rw");
    }

    if ((flags & MNT_LOCAL) != 0)
    {
        options.emplace_back("local");
    }
    if ((flags & MNT_DONTBROWSE) != 0)
    {
        options.emplace_back("nobrowse");
    }

    std::ostringstream out;
    for (std::size_t i = 0; i < options.size(); ++i)
    {
        if (i > 0)
        {
            out << ',';
        }
        out << options[i];
    }

    return out.str();
}

std::string fd_kind(uint32_t type)
{
    switch (type)
    {
        case PROX_FDTYPE_VNODE:
            return "file";
        case PROX_FDTYPE_SOCKET:
            return "socket";
        case PROX_FDTYPE_PSHM:
            return "shared-memory";
        case PROX_FDTYPE_PSEM:
            return "semaphore";
        case PROX_FDTYPE_KQUEUE:
            return "kqueue";
        case PROX_FDTYPE_PIPE:
            return "pipe";
        case PROX_FDTYPE_FSEVENTS:
            return "fsevents";
        default:
            return "other";
    }
}

std::string vnode_fd_path(Pid pid, int fd)
{
    vnode_fdinfowithpath info{};
    int const bytes = proc_pidfdinfo(pid, fd, PROC_PIDFDVNODEPATHINFO, &info, PROC_PIDFDVNODEPATHINFO_SIZE);
    if (bytes != PROC_PIDFDVNODEPATHINFO_SIZE)
    {
        return {};
    }

    return fixed_c_string(info.pvip.vip_path, sizeof(info.pvip.vip_path));
}

std::string tcp_state(int state)
{
    switch (state)
    {
        case TSI_S_CLOSED:
            return "CLOSED";
        case TSI_S_LISTEN:
            return "LISTEN";
        case TSI_S_SYN_SENT:
            return "SYN_SENT";
        case TSI_S_SYN_RECEIVED:
            return "SYN_RECV";
        case TSI_S_ESTABLISHED:
            return "ESTABLISHED";
        case TSI_S__CLOSE_WAIT:
            return "CLOSE_WAIT";
        case TSI_S_FIN_WAIT_1:
            return "FIN_WAIT1";
        case TSI_S_CLOSING:
            return "CLOSING";
        case TSI_S_LAST_ACK:
            return "LAST_ACK";
        case TSI_S_FIN_WAIT_2:
            return "FIN_WAIT2";
        case TSI_S_TIME_WAIT:
            return "TIME_WAIT";
        default:
            return "UNKNOWN";
    }
}

std::string ipv4_text(in_addr const& address)
{
    std::array<char, INET_ADDRSTRLEN> buffer{};
    if (inet_ntop(AF_INET, &address, buffer.data(), static_cast<socklen_t>(buffer.size())) == nullptr)
    {
        return "0.0.0.0";
    }

    return buffer.data();
}

std::string ipv6_text(in6_addr const& address)
{
    std::array<char, INET6_ADDRSTRLEN> buffer{};
    if (inet_ntop(AF_INET6, &address, buffer.data(), static_cast<socklen_t>(buffer.size())) == nullptr)
    {
        return "::";
    }

    return buffer.data();
}

std::optional<SocketInfo> socket_from_fd(Pid pid, std::string const& process_name, proc_fdinfo const& fd)
{
    socket_fdinfo info{};
    int const bytes = proc_pidfdinfo(pid, fd.proc_fd, PROC_PIDFDSOCKETINFO, &info, PROC_PIDFDSOCKETINFO_SIZE);
    if (bytes != PROC_PIDFDSOCKETINFO_SIZE)
    {
        return std::nullopt;
    }

    SocketInfo socket;
    socket.pid = pid;
    socket.process_name = process_name;
    socket.inode = info.psi.soi_stat.vst_ino;

    auto const family = info.psi.soi_family;
    auto const protocol = info.psi.soi_protocol;
    if (family != AF_INET && family != AF_INET6)
    {
        socket.protocol = "unix";
        socket.state = info.psi.soi_state == 0 ? "OPEN" : "ACTIVE";
        return socket;
    }

    in_sockinfo const* inet = nullptr;
    if (info.psi.soi_kind == SOCKINFO_TCP)
    {
        inet = &info.psi.soi_proto.pri_tcp.tcpsi_ini;
        socket.state = tcp_state(info.psi.soi_proto.pri_tcp.tcpsi_state);
    }
    else if (info.psi.soi_kind == SOCKINFO_IN)
    {
        inet = &info.psi.soi_proto.pri_in;
        socket.state = "OPEN";
    }
    if (inet == nullptr)
    {
        return std::nullopt;
    }

    bool const ipv6 = family == AF_INET6 || (inet->insi_vflag & INI_IPV6) != 0;
    if (ipv6)
    {
        socket.local_address = ipv6_text(inet->insi_laddr.ina_6);
        socket.remote_address = ipv6_text(inet->insi_faddr.ina_6);
    }
    else
    {
        socket.local_address = ipv4_text(inet->insi_laddr.ina_46.i46a_addr4);
        socket.remote_address = ipv4_text(inet->insi_faddr.ina_46.i46a_addr4);
    }

    socket.local_port = static_cast<uint16_t>(ntohs(static_cast<uint16_t>(inet->insi_lport)));
    socket.remote_port = static_cast<uint16_t>(ntohs(static_cast<uint16_t>(inet->insi_fport)));
    if (protocol == IPPROTO_TCP)
    {
        socket.protocol = ipv6 ? "tcp6" : "tcp4";
    }
    else if (protocol == IPPROTO_UDP)
    {
        socket.protocol = ipv6 ? "udp6" : "udp4";
    }
    else
    {
        socket.protocol = ipv6 ? "ip6" : "ip4";
    }

    return socket;
}

std::vector<proc_fdinfo> fd_infos(Pid pid)
{
    int bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
    if (bytes <= 0)
    {
        return {};
    }

    std::vector<proc_fdinfo> fds(static_cast<std::size_t>(bytes) / sizeof(proc_fdinfo));
    bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(), bytes);
    if (bytes <= 0)
    {
        return {};
    }

    fds.resize(static_cast<std::size_t>(bytes) / sizeof(proc_fdinfo));
    return fds;
}

std::chrono::seconds read_uptime()
{
    timeval boot_time{};
    std::size_t size = sizeof(boot_time);
    int mib[] = {CTL_KERN, KERN_BOOTTIME};
    if (sysctl(mib, 2, &boot_time, &size, nullptr, 0) != 0)
    {
        return std::chrono::seconds{0};
    }

    timeval now{};
    gettimeofday(&now, nullptr);
    return std::chrono::seconds{now.tv_sec - boot_time.tv_sec};
}

std::string pid_label(Pid pid)
{
    return "PID " + std::to_string(pid);
}

uint64_t rate_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0;
    }

    return static_cast<uint64_t>(std::llround(static_cast<double>(current - previous) / elapsed.count()));
}

} // namespace

TargetIdentity LocalMacBackend::identity() const
{
    return TargetIdentity{TargetOs::macos, "macOS", macos_version(), host_name(), true};
}

TargetCapabilities LocalMacBackend::capabilities() const
{
    TargetCapabilities capabilities;
    capabilities.processes = true;
    capabilities.process_details = true;
    capabilities.process_signals = true;
    capabilities.process_tree_signals = true;
    capabilities.process_group_signals = true;
    capabilities.process_priority = true;
    capabilities.performance = true;
    capabilities.disks = true;
    capabilities.disk_actions = true;
    capabilities.services = true;
    capabilities.service_actions = true;
    capabilities.startup_entries = true;
    capabilities.startup_actions = true;
    capabilities.connections = true;
    capabilities.gpus = true;
    capabilities.sensors = true;
    return capabilities;
}

SystemSnapshot LocalMacBackend::sample(SampleOptions const& options)
{
    auto const now = std::chrono::steady_clock::now();

    SystemSnapshot snapshot;
    snapshot.at = now;
    snapshot.performance = read_performance();
    assign_cpu_usage(snapshot.performance);
    assign_disk_rates(snapshot.performance, now);

    auto const processes = list_process_infos();
    snapshot.processes.reserve(processes.size());
    for (auto const& process : processes)
    {
        ProcessRow row;
        row.info = process;
        row.metrics.rss_bytes = process.rss_bytes;
        row.metrics.vms_bytes = process.vms_bytes;
        snapshot.processes.push_back(std::move(row));
    }
    assign_process_metrics(snapshot.processes, now, snapshot.performance.memory.total_bytes);

    if (options.collect_services)
    {
        snapshot.services = list_launchd_units();
    }
    if (options.collect_startup)
    {
        snapshot.startup_entries = list_startup_entries();
    }
    if (options.collect_connections)
    {
        snapshot.connections = list_connections(processes);
    }

    snapshot.bpf.available = false;
    snapshot.bpf.loaded = false;
    snapshot.bpf.privileged = false;
    snapshot.bpf.status = "Linux eBPF collectors are not available on macOS";
    snapshot.bpf.collectors = {"proc_events: unavailable on macOS",
                               "net_io: unavailable on macOS",
                               "disk_io: unavailable on macOS"};

    snapshot.pid_info_failures = static_cast<uint64_t>(proc_pidinfo_failures_);
    proc_pidinfo_failures_ = 0;

    previous_at_ = now;
    return snapshot;
}

PerformanceSnapshot LocalMacBackend::read_performance() const
{
    PerformanceSnapshot snapshot;

    processor_info_array_t cpu_info = nullptr;
    mach_msg_type_number_t cpu_info_count = 0;
    natural_t cpu_count = 0;
    kern_return_t const cpu_rc = host_processor_info(
            mach_host_self(), PROCESSOR_CPU_LOAD_INFO, &cpu_count, &cpu_info, &cpu_info_count);
    if (cpu_rc == KERN_SUCCESS && cpu_info != nullptr)
    {
        snapshot.cpus.reserve(cpu_count + 1);
        CpuCoreSample total;
        total.id = "cpu";

        for (natural_t index = 0; index < cpu_count; ++index)
        {
            auto const* load = cpu_info + (CPU_STATE_MAX * index);
            CpuCoreSample cpu;
            cpu.id = "cpu" + std::to_string(index);
            cpu.user = static_cast<uint64_t>(load[CPU_STATE_USER]);
            cpu.nice = static_cast<uint64_t>(load[CPU_STATE_NICE]);
            cpu.system = static_cast<uint64_t>(load[CPU_STATE_SYSTEM]);
            cpu.idle = static_cast<uint64_t>(load[CPU_STATE_IDLE]);
            total.user += cpu.user;
            total.nice += cpu.nice;
            total.system += cpu.system;
            total.idle += cpu.idle;
            snapshot.cpus.push_back(std::move(cpu));
        }

        snapshot.cpus.insert(snapshot.cpus.begin(), std::move(total));
        (void)vm_deallocate(
                mach_task_self(), reinterpret_cast<vm_address_t>(cpu_info), cpu_info_count * sizeof(integer_t));
    }

    if (auto const total_memory = sysctl_value<uint64_t>("hw.memsize"))
    {
        snapshot.memory.total_bytes = *total_memory;
    }

    vm_size_t page_size = 0;
    (void)host_page_size(mach_host_self(), &page_size);
    vm_statistics64_data_t vm_stats{};
    mach_msg_type_number_t vm_count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vm_stats), &vm_count) ==
        KERN_SUCCESS)
    {
        uint64_t const page = page_size == 0 ? 4096ULL : static_cast<uint64_t>(page_size);
        snapshot.memory.free_bytes = static_cast<uint64_t>(vm_stats.free_count) * page;
        snapshot.memory.cached_bytes =
                static_cast<uint64_t>(vm_stats.inactive_count + vm_stats.speculative_count) * page;
        snapshot.memory.buffers_bytes = static_cast<uint64_t>(vm_stats.wire_count) * page;
        snapshot.memory.available_bytes = snapshot.memory.free_bytes + snapshot.memory.cached_bytes;
    }

    xsw_usage swap{};
    std::size_t swap_size = sizeof(swap);
    if (sysctlbyname("vm.swapusage", &swap, &swap_size, nullptr, 0) == 0)
    {
        snapshot.memory.swap_total_bytes = swap.xsu_total;
        snapshot.memory.swap_free_bytes = swap.xsu_avail;
    }

    struct statfs* mounts = nullptr;
    int const mount_count = getmntinfo(&mounts, MNT_NOWAIT);
    for (int index = 0; index < mount_count; ++index)
    {
        auto const& entry = mounts[index];
        MountSample mount;
        mount.source = entry.f_mntfromname;
        mount.mount_point = entry.f_mntonname;
        mount.filesystem = entry.f_fstypename;
        mount.options = mount_options(entry.f_flags);
        uint64_t const block_size = static_cast<uint64_t>(entry.f_bsize);
        mount.total_bytes = static_cast<uint64_t>(entry.f_blocks) * block_size;
        uint64_t const free_bytes = static_cast<uint64_t>(entry.f_bfree) * block_size;
        mount.available_bytes = static_cast<uint64_t>(entry.f_bavail) * block_size;
        mount.used_bytes = mount.total_bytes > free_bytes ? mount.total_bytes - free_bytes : 0;
        if (mount.total_bytes > 0)
        {
            mount.used_percent =
                    (static_cast<double>(mount.used_bytes) / static_cast<double>(mount.total_bytes)) * 100.0;
        }
        snapshot.mounts.push_back(std::move(mount));
    }

    snapshot.disks = MacDiskProvider().read_disks();
    append_macos_mount_disks(snapshot.disks, snapshot.mounts);

    ifaddrs* interfaces = nullptr;
    if (getifaddrs(&interfaces) == 0)
    {
        for (ifaddrs const* current = interfaces; current != nullptr; current = current->ifa_next)
        {
            if (current->ifa_addr == nullptr || current->ifa_addr->sa_family != AF_LINK || current->ifa_data == nullptr)
            {
                continue;
            }

            auto const* data = static_cast<if_data const*>(current->ifa_data);
            NetworkInterfaceSample net;
            net.name = current->ifa_name;
            net.rx_bytes = data->ifi_ibytes;
            net.tx_bytes = data->ifi_obytes;
            net.rx_packets = data->ifi_ipackets;
            net.tx_packets = data->ifi_opackets;
            net.up = (current->ifa_flags & IFF_UP) != 0;
            snapshot.networks.push_back(std::move(net));
        }
        freeifaddrs(interfaces);
    }

    double loads[3] = {};
    if (getloadavg(loads, 3) == 3)
    {
        snapshot.load1 = loads[0];
        snapshot.load5 = loads[1];
        snapshot.load15 = loads[2];
    }

    utsname uts{};
    if (uname(&uts) == 0)
    {
        snapshot.kernel_release = uts.release;
    }
    snapshot.distro = "macOS " + macos_version();
    snapshot.uptime = read_uptime();
    snapshot.gpus = MacGpuProvider().read_gpus();
    snapshot.sensors = MacSensorsProvider().read_sensors();
    return snapshot;
}

std::vector<ProcessInfo> LocalMacBackend::list_process_infos() const
{
    std::vector<ProcessInfo> processes;
    for (Pid const pid : all_pids())
    {
        if (auto process = read_process_info(pid))
        {
            processes.push_back(std::move(*process));
        }
    }

    return processes;
}

std::optional<ProcessInfo> LocalMacBackend::read_process_info(Pid pid) const
{
    auto const bsd = read_bsd_info(pid);
    if (!bsd)
    {
        ++proc_pidinfo_failures_;
        return std::nullopt;
    }

    auto const task = read_task_info(pid);
    // Task info is optional — may fail on recent macOS under SIP/permission
    // restrictions. BSD info alone provides PID, name, state, flags.

    ProcessInfo process;
    process.pid = static_cast<Pid>(bsd->pbi_pid);
    process.ppid = static_cast<Pid>(bsd->pbi_ppid);
    process.name = fixed_c_string(bsd->pbi_name[0] != '\0' ? bsd->pbi_name : bsd->pbi_comm,
                                  bsd->pbi_name[0] != '\0' ? sizeof(bsd->pbi_name) : sizeof(bsd->pbi_comm));
    process.command = process_path(pid);
    if (process.command.empty())
    {
        process.command = process.name;
    }
    process.exe_path = process.command;
    process.user = user_name(bsd->pbi_uid);
    process.uid = bsd->pbi_uid;
    process.gid = bsd->pbi_gid;
    process.state = process_state(bsd->pbi_status);
    process.start_time_ticks = bsd->pbi_start_tvsec;
    process.fd_count = bsd->pbi_nfiles;
    process.nice = bsd->pbi_nice;
    process.is_kernel_thread = (bsd->pbi_flags & PROC_FLAG_SYSTEM) != 0;

    if (task)
    {
        process.total_cpu_ticks = task->pti_total_user + task->pti_total_system;
        process.rss_bytes = task->pti_resident_size;
        process.vms_bytes = task->pti_virtual_size;
        process.priority = task->pti_priority;
        process.thread_count = task->pti_threadnum;
    }
    // else: total_cpu_ticks, rss_bytes, vms_bytes, priority, thread_count stay at 0

    if (auto const io = MacProcessDetailsProvider().read_io_counters(pid))
    {
        process.read_bytes = io->read_bytes;
        process.write_bytes = io->write_bytes;
    }

    return process;
}

std::vector<ServiceUnit> LocalMacBackend::list_launchd_units() const
{
    std::vector<ServiceUnit> units;
    bool first = true;
    for (auto const& line : run_command_lines("/bin/launchctl list 2>/dev/null"))
    {
        if (first)
        {
            first = false;
            continue;
        }

        auto const fields = split_ws(line);
        if (fields.size() < 3)
        {
            continue;
        }

        ServiceUnit unit;
        unit.name = fields[2];
        unit.scope = "user";
        unit.kind = "launchd";
        unit.load_state = "loaded";
        unit.active_state = fields[0] == "-" ? "inactive" : "active";
        unit.sub_state = fields[1] == "0" ? "ok" : "status " + fields[1];
        unit.description = unit.name;
        units.push_back(std::move(unit));
    }

    if (units.empty())
    {
        for (auto const& entry : list_startup_entries())
        {
            ServiceUnit unit;
            unit.name = entry.name;
            unit.scope = launchd_scope_for_plist_path(entry.path);
            unit.kind = "launchd";
            unit.load_state = "plist";
            unit.active_state = "unknown";
            unit.sub_state = entry.enabled ? "enabled" : "disabled";
            unit.description = entry.path;
            units.push_back(std::move(unit));
        }
    }

    std::sort(units.begin(), units.end(), [](auto const& lhs, auto const& rhs) { return lhs.name < rhs.name; });
    return units;
}

std::vector<StartupEntry> LocalMacBackend::list_startup_entries() const
{
    auto const user_enabled_states =
            parse_launchd_enabled_states(run_command_lines("/bin/launchctl print-disabled " +
                                                           launchd_domain_for_scope("user") + " 2>/dev/null"));
    auto const system_enabled_states =
            parse_launchd_enabled_states(run_command_lines("/bin/launchctl print-disabled " +
                                                           launchd_domain_for_scope("system") + " 2>/dev/null"));

    std::vector<std::pair<std::filesystem::path, std::string>> roots = {
            {"/System/Library/LaunchAgents", "launch-agent-system"},
            {"/System/Library/LaunchDaemons", "launch-daemon-system"},
            {"/Library/LaunchAgents", "launch-agent"},
            {"/Library/LaunchDaemons", "launch-daemon"},
    };

    if (char const* home = std::getenv("HOME"))
    {
        roots.emplace_back(std::filesystem::path(home) / "Library" / "LaunchAgents", "launch-agent-user");
    }

    std::vector<StartupEntry> entries;
    std::error_code error;
    for (auto const& [root, source] : roots)
    {
        for (auto const& entry : std::filesystem::directory_iterator(root, error))
        {
            if (error || !entry.is_regular_file(error) || entry.path().extension() != ".plist")
            {
                continue;
            }

            StartupEntry startup;
            startup.name = entry.path().stem().string();
            startup.source = source;
            startup.kind = "launchd-plist";
            startup.path = entry.path().string();
            auto const scope = launchd_scope_for_plist_path(startup.path);
            startup.command = "launchctl bootstrap " + launchd_domain_for_scope(scope) + " " + startup.path;
            auto const& enabled_states = scope == "system" ? system_enabled_states : user_enabled_states;
            if (auto const state = enabled_states.find(startup.name); state != enabled_states.end())
            {
                startup.enabled = state->second;
            }
            else
            {
                startup.enabled = true;
            }
            entries.push_back(std::move(startup));
        }
        error.clear();
    }

    std::sort(entries.begin(), entries.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.source != rhs.source)
        {
            return lhs.source < rhs.source;
        }
        return lhs.name < rhs.name;
    });
    return entries;
}

std::vector<SocketInfo> LocalMacBackend::list_connections(std::vector<ProcessInfo> const& processes) const
{
    std::vector<SocketInfo> sockets;
    for (auto const& process : processes)
    {
        auto process_sockets = read_process_sockets(process);
        sockets.insert(sockets.end(),
                       std::make_move_iterator(process_sockets.begin()),
                       std::make_move_iterator(process_sockets.end()));
    }

    std::sort(sockets.begin(), sockets.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.protocol != rhs.protocol)
        {
            return lhs.protocol < rhs.protocol;
        }
        if (lhs.local_port != rhs.local_port)
        {
            return lhs.local_port < rhs.local_port;
        }
        return lhs.process_name < rhs.process_name;
    });
    return sockets;
}

std::vector<FileDescriptorInfo> LocalMacBackend::read_fds(Pid pid) const
{
    std::vector<FileDescriptorInfo> out;
    for (auto const& fd : fd_infos(pid))
    {
        FileDescriptorInfo info;
        info.fd = fd.proc_fd;
        info.kind = fd_kind(fd.proc_fdtype);
        if (fd.proc_fdtype == PROX_FDTYPE_VNODE)
        {
            info.target = vnode_fd_path(pid, fd.proc_fd);
        }
        out.push_back(std::move(info));
    }

    return out;
}

std::vector<SocketInfo> LocalMacBackend::read_process_sockets(ProcessInfo const& process) const
{
    std::vector<SocketInfo> sockets;
    for (auto const& fd : fd_infos(process.pid))
    {
        if (fd.proc_fdtype != PROX_FDTYPE_SOCKET)
        {
            continue;
        }

        if (auto socket = socket_from_fd(process.pid, process.name, fd))
        {
            sockets.push_back(std::move(*socket));
        }
    }

    return sockets;
}

ProcessDetails LocalMacBackend::read_process_details(Pid pid) const
{
    ProcessDetails details;
    auto const processes = list_process_infos();
    for (auto const& process : processes)
    {
        if (process.pid == pid)
        {
            MacProcessDetailsProvider process_details;
            details.info = process;
            details.fds = read_fds(pid);
            details.threads = process_details.read_threads(pid);
            details.maps = process_details.read_maps(pid);
            details.sockets = read_process_sockets(process);
            details.environment = process_details.read_environment(pid);
            details.credentials.real_uid = process.uid;
            details.credentials.effective_uid = process.uid;
            details.credentials.saved_uid = process.uid;
            details.credentials.fs_uid = process.uid;
            details.credentials.real_gid = process.gid;
            details.credentials.effective_gid = process.gid;
            details.credentials.saved_gid = process.gid;
            details.credentials.fs_gid = process.gid;
            break;
        }
    }

    for (auto const& process : processes)
    {
        if (process.pid == details.info.ppid)
        {
            details.parent = process;
        }
        if (process.ppid == pid)
        {
            details.children.push_back(process);
        }
    }

    proc_vnodepathinfo path_info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDVNODEPATHINFO, 0, &path_info, PROC_PIDVNODEPATHINFO_SIZE);
    if (bytes == PROC_PIDVNODEPATHINFO_SIZE)
    {
        details.info.cwd = fixed_c_string(path_info.pvi_cdir.vip_path, sizeof(path_info.pvi_cdir.vip_path));
    }

    return details;
}

ActionResult LocalMacBackend::run_process_action(TargetProcessActionRequest const& request) const
{
    switch (request.action)
    {
        case TargetProcessAction::terminate:
            return send_signal(request.pid, SIGTERM, "SIGTERM");
        case TargetProcessAction::kill:
            return send_signal(request.pid, SIGKILL, "SIGKILL");
        case TargetProcessAction::terminate_tree:
            return send_tree_signal(request.pid, SIGTERM, "SIGTERM");
        case TargetProcessAction::kill_tree:
            return send_tree_signal(request.pid, SIGKILL, "SIGKILL");
        case TargetProcessAction::terminate_group:
            return send_group_signal(request.pid, SIGTERM, "SIGTERM");
        case TargetProcessAction::kill_group:
            return send_group_signal(request.pid, SIGKILL, "SIGKILL");
        case TargetProcessAction::stop:
            return send_signal(request.pid, SIGSTOP, "SIGSTOP");
        case TargetProcessAction::resume:
            return send_signal(request.pid, SIGCONT, "SIGCONT");
        case TargetProcessAction::set_priority:
            return set_priority(request.pid, request.nice);
        case TargetProcessAction::freeze_cgroup:
        case TargetProcessAction::thaw_cgroup:
            return {false, "macOS does not expose Linux cgroup freezer semantics"};
        case TargetProcessAction::set_affinity:
            return {false, "macOS does not expose Linux-style process CPU affinity"};
    }

    return {false, "unknown process action"};
}

ServiceDetails LocalMacBackend::read_service_details(UnitName const& name, std::string scope, std::size_t) const
{
    ServiceDetails details;
    details.name = name;
    details.scope = std::move(scope);
    details.description = name;
    details.load_state = "loaded";
    if (!is_safe_launchd_label(name))
    {
        details.status_lines.push_back("refusing unsafe launchd label");
        return details;
    }

    details.status_lines = run_command_lines("/bin/launchctl print " + launchd_target(details.scope, name) + " 2>&1");
    if (details.status_lines.empty())
    {
        details.status_lines.push_back("launchd details are unavailable for " + name);
    }
    else
    {
        apply_launchd_print_details(details, details.status_lines);
    }

    return details;
}

ActionResult LocalMacBackend::run_service_action(TargetServiceActionRequest const& request) const
{
    return run_launchd_service_action(request);
}

ActionResult LocalMacBackend::run_startup_action(TargetStartupActionRequest const& request) const
{
    return run_launchd_startup_action(request);
}

ActionResult LocalMacBackend::run_disk_action(TargetDiskAction action) const
{
    return run_macos_disk_action(action);
}

ActionResult LocalMacBackend::send_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }

    errno = 0;
    if (::kill(pid, signal) == 0)
    {
        return {true, std::string(name) + " sent to " + pid_label(pid)};
    }

    return {false, std::string(name) + " failed for " + pid_label(pid) + ": " + std::strerror(errno)};
}

ActionResult LocalMacBackend::send_tree_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 1)
    {
        return {false, "invalid PID"};
    }

    auto const processes = list_process_infos();
    std::map<Pid, std::vector<Pid>> children;
    bool root_seen = false;
    for (auto const& process : processes)
    {
        if (process.pid == pid)
        {
            root_seen = true;
        }
        if (process.ppid > 0 && process.pid != process.ppid)
        {
            children[process.ppid].push_back(process.pid);
        }
    }

    std::vector<Pid> targets;
    auto visit = [&](auto const& self, Pid current) -> void {
        if (auto const it = children.find(current); it != children.end())
        {
            for (Pid const child : it->second)
            {
                self(self, child);
            }
        }
        targets.push_back(current);
    };

    if (root_seen)
    {
        visit(visit, pid);
    }
    else
    {
        targets.push_back(pid);
    }

    std::vector<std::string> errors;
    for (Pid const target : targets)
    {
        auto const result = send_signal(target, signal, name);
        if (!result.ok)
        {
            errors.push_back(result.message);
        }
    }

    if (errors.empty())
    {
        return {true,
                std::string(name) + " sent to process tree rooted at " + pid_label(pid) + " (" +
                        std::to_string(targets.size()) + " processes)"};
    }

    return {false, std::string(name) + " partially failed for process tree " + pid_label(pid) + ": " + errors.front()};
}

ActionResult LocalMacBackend::send_group_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 1)
    {
        return {false, "invalid PID"};
    }

    errno = 0;
    pid_t const pgid = getpgid(pid);
    if (pgid <= 1)
    {
        return {false, "process group lookup failed for " + pid_label(pid) + ": " + std::strerror(errno)};
    }

    errno = 0;
    if (::kill(-pgid, signal) == 0)
    {
        return {true, std::string(name) + " sent to process group " + std::to_string(pgid)};
    }

    return {false,
            std::string(name) + " failed for process group " + std::to_string(pgid) + ": " + std::strerror(errno)};
}

ActionResult LocalMacBackend::set_priority(Pid pid, int nice) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }
    if (nice < -20 || nice > 19)
    {
        return {false, "nice must be between -20 and 19"};
    }

    errno = 0;
    if (setpriority(PRIO_PROCESS, static_cast<id_t>(pid), nice) == 0)
    {
        return {true, "priority updated for " + pid_label(pid)};
    }

    return {false, "priority update failed for " + pid_label(pid) + ": " + std::strerror(errno)};
}

void LocalMacBackend::assign_cpu_usage(PerformanceSnapshot& performance)
{
    for (auto& cpu : performance.cpus)
    {
        auto const total = cpu.user + cpu.nice + cpu.system + cpu.idle;
        auto const idle = cpu.idle;
        if (auto const previous = previous_cpus_.find(cpu.id); previous != previous_cpus_.end())
        {
            auto const previous_total =
                    previous->second.user + previous->second.nice + previous->second.system + previous->second.idle;
            auto const previous_idle = previous->second.idle;
            if (total >= previous_total && idle >= previous_idle)
            {
                auto const total_delta = total - previous_total;
                auto const idle_delta = idle - previous_idle;
                if (total_delta > 0)
                {
                    cpu.usage_percent =
                            (static_cast<double>(total_delta - idle_delta) / static_cast<double>(total_delta)) * 100.0;
                }
            }
        }

        previous_cpus_[cpu.id] = cpu;
    }
}

void LocalMacBackend::assign_disk_rates(PerformanceSnapshot& performance, std::chrono::steady_clock::time_point now)
{
    auto const elapsed = previous_at_.time_since_epoch().count() == 0
                                 ? std::chrono::duration<double>(0.0)
                                 : std::chrono::duration<double>(now - previous_at_);
    std::unordered_set<std::string> seen;
    seen.reserve(performance.disks.size());

    for (auto& disk : performance.disks)
    {
        if (auto const previous = previous_disks_.find(disk.name); previous != previous_disks_.end())
        {
            assign_macos_disk_rates(disk, previous->second, elapsed);
        }

        previous_disks_[disk.name] = disk;
        seen.insert(disk.name);
    }

    for (auto it = previous_disks_.begin(); it != previous_disks_.end();)
    {
        if (!seen.contains(it->first))
        {
            it = previous_disks_.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

void LocalMacBackend::assign_process_metrics(std::vector<ProcessRow>& rows,
                                             std::chrono::steady_clock::time_point now,
                                             uint64_t total_memory)
{
    auto const elapsed = previous_at_.time_since_epoch().count() == 0
                                 ? std::chrono::duration<double>(0.0)
                                 : std::chrono::duration<double>(now - previous_at_);
    auto const cpu_count = std::max<std::size_t>(1, std::thread::hardware_concurrency());
    std::unordered_set<Pid> seen;
    seen.reserve(rows.size());

    for (auto& row : rows)
    {
        if (auto const previous = previous_processes_.find(row.info.pid); previous != previous_processes_.end())
        {
            if (row.info.total_cpu_ticks >= previous->second.cpu_time && elapsed.count() > 0.0)
            {
                double const cpu_seconds =
                        static_cast<double>(row.info.total_cpu_ticks - previous->second.cpu_time) / 1'000'000'000.0;
                row.metrics.cpu_percent = (cpu_seconds / elapsed.count()) * (100.0 / static_cast<double>(cpu_count));
            }

            row.metrics.read_bytes_per_sec =
                    rate_per_second(row.info.read_bytes, previous->second.read_bytes, elapsed);
            row.metrics.write_bytes_per_sec =
                    rate_per_second(row.info.write_bytes, previous->second.write_bytes, elapsed);
        }

        previous_processes_[row.info.pid] =
                PreviousProcess{row.info.total_cpu_ticks, row.info.read_bytes, row.info.write_bytes};
        seen.insert(row.info.pid);
    }

    for (auto it = previous_processes_.begin(); it != previous_processes_.end();)
    {
        if (!seen.contains(it->first))
        {
            it = previous_processes_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    assign_severity_scores(rows, total_memory);
    std::sort(rows.begin(), rows.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.metrics.severity_score != rhs.metrics.severity_score)
        {
            return lhs.metrics.severity_score > rhs.metrics.severity_score;
        }
        return lhs.info.pid < rhs.info.pid;
    });
}

} // namespace lt
