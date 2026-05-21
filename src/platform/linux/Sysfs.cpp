#include "platform/linux/Sysfs.hpp"

#include "platform/linux/Gpu.hpp"
#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Procfs.hpp"
#include "platform/linux/Sensors.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <unordered_map>
#include <utility>

namespace lt
{

namespace
{

uint64_t read_stat_file(std::filesystem::path const& path)
{
    auto const text = linux_helpers::trim(linux_helpers::read_text_file(path).value_or("0"));
    return linux_helpers::parse_u64(text).value_or(0);
}

uint64_t meminfo_bytes(std::unordered_map<std::string, std::string> const& meminfo, std::string const& key)
{
    auto const it = meminfo.find(key);
    if (it == meminfo.end())
    {
        return 0;
    }
    auto const fields = linux_helpers::split_ws(it->second);
    if (fields.empty())
    {
        return 0;
    }
    return linux_helpers::parse_u64(fields.front()).value_or(0) * 1024ULL;
}

double pressure_avg10(std::filesystem::path const& path, std::string const& key)
{
    for (auto const& line : linux_helpers::read_lines(path))
    {
        if (!line.starts_with(key))
        {
            continue;
        }
        for (auto const& field : linux_helpers::split_ws(line))
        {
            constexpr std::string_view prefix = "avg10=";
            if (field.starts_with(prefix))
            {
                try
                {
                    return std::stod(field.substr(prefix.size()));
                }
                catch (...)
                {
                    return 0.0;
                }
            }
        }
    }
    return 0.0;
}

std::string decode_mountinfo_escapes(std::string_view value)
{
    std::string decoded;
    decoded.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i)
    {
        if (value[i] != '\\' || i + 3 >= value.size())
        {
            decoded.push_back(value[i]);
            continue;
        }
        auto const is_octal = [](char c) { return c >= '0' && c <= '7'; };
        if (!is_octal(value[i + 1]) || !is_octal(value[i + 2]) || !is_octal(value[i + 3]))
        {
            decoded.push_back(value[i]);
            continue;
        }
        int const ch = ((value[i + 1] - '0') << 6) | ((value[i + 2] - '0') << 3) | (value[i + 3] - '0');
        decoded.push_back(static_cast<char>(ch));
        i += 3;
    }
    return decoded;
}

} // namespace

SysfsProvider::SysfsProvider(std::filesystem::path proc_root, std::filesystem::path sys_root)
    : proc_root_(std::move(proc_root))
    , sys_root_(std::move(sys_root))
{}

PerformanceSnapshot SysfsProvider::read_performance() const
{
    PerformanceSnapshot snapshot;
    snapshot.cpus = read_cpus();
    snapshot.memory = read_memory();
    snapshot.disks = read_disks();
    snapshot.mounts = read_mounts();
    snapshot.networks = read_networks();
    snapshot.sensors = SensorsProvider(sys_root_ / "class" / "hwmon").read_sensors();
    snapshot.gpus = GpuProvider(sys_root_ / "class" / "drm").read_gpus();
    snapshot.uptime = read_uptime();
    snapshot.kernel_release = read_kernel_release();
    snapshot.distro = read_distro();

    std::ifstream load(proc_root_ / "loadavg");
    load >> snapshot.load1 >> snapshot.load5 >> snapshot.load15;
    return snapshot;
}

std::vector<CpuCoreSample> SysfsProvider::read_cpus() const
{
    std::vector<CpuCoreSample> cpus;
    std::ifstream in(proc_root_ / "stat");
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.starts_with("cpu"))
        {
            continue;
        }
        std::istringstream stream(line);
        CpuCoreSample cpu;
        stream >> cpu.id >> cpu.user >> cpu.nice >> cpu.system >> cpu.idle >> cpu.iowait >> cpu.irq >> cpu.softirq >>
                cpu.steal;
        cpus.push_back(cpu);
    }
    return cpus;
}

MemorySample SysfsProvider::read_memory() const
{
    auto const meminfo = parse_key_value_lines(linux_helpers::read_lines(proc_root_ / "meminfo"));
    MemorySample memory;
    memory.total_bytes = meminfo_bytes(meminfo, "MemTotal");
    memory.available_bytes = meminfo_bytes(meminfo, "MemAvailable");
    memory.free_bytes = meminfo_bytes(meminfo, "MemFree");
    memory.buffers_bytes = meminfo_bytes(meminfo, "Buffers");
    memory.cached_bytes = meminfo_bytes(meminfo, "Cached");
    memory.swap_total_bytes = meminfo_bytes(meminfo, "SwapTotal");
    memory.swap_free_bytes = meminfo_bytes(meminfo, "SwapFree");
    memory.pressure_some_avg10 = pressure_avg10(proc_root_ / "pressure" / "memory", "some");
    memory.pressure_full_avg10 = pressure_avg10(proc_root_ / "pressure" / "memory", "full");
    return memory;
}

std::vector<DiskSample> SysfsProvider::read_disks() const
{
    std::vector<DiskSample> disks;
    std::ifstream in(proc_root_ / "diskstats");
    std::string line;
    while (std::getline(in, line))
    {
        std::istringstream stream(line);
        DiskSample disk;
        stream >> disk.major >> disk.minor >> disk.name >> disk.reads_completed >> disk.reads_merged >>
                disk.sectors_read >> disk.read_ms >> disk.writes_completed >> disk.writes_merged >>
                disk.sectors_written >> disk.write_ms >> disk.in_flight >> disk.io_ms >> disk.weighted_io_ms;
        if (disk.name.empty())
        {
            continue;
        }

        auto const block = sys_root_ / "class" / "block" / disk.name;
        disk.size_bytes = read_stat_file(block / "size") * 512ULL;
        disk.logical_block_size = read_stat_file(block / "queue" / "logical_block_size");
        disk.physical_block_size = read_stat_file(block / "queue" / "physical_block_size");
        disk.rotational = read_stat_file(block / "queue" / "rotational") != 0;
        disk.removable = read_stat_file(block / "removable") != 0;
        std::error_code ec;
        disk.partition = std::filesystem::exists(block / "partition", ec);
        disk.model = linux_helpers::trim(linux_helpers::read_text_file(block / "device" / "model").value_or(""));
        disk.vendor = linux_helpers::trim(linux_helpers::read_text_file(block / "device" / "vendor").value_or(""));
        disk.scheduler = linux_helpers::trim(linux_helpers::read_text_file(block / "queue" / "scheduler").value_or(""));
        disks.push_back(std::move(disk));
    }
    return disks;
}

std::vector<MountSample> SysfsProvider::read_mounts() const
{
    std::vector<MountSample> mounts;
    for (auto const& line : linux_helpers::read_lines(proc_root_ / "self" / "mountinfo"))
    {
        auto const fields = linux_helpers::split_ws(line);
        auto const separator = std::find(fields.begin(), fields.end(), "-");
        if (separator == fields.end())
        {
            continue;
        }
        auto const separator_index = static_cast<std::size_t>(std::distance(fields.begin(), separator));
        if (separator_index < 6 || separator_index + 2 >= fields.size())
        {
            continue;
        }

        MountSample mount;
        mount.mount_point = decode_mountinfo_escapes(fields[4]);
        mount.options = decode_mountinfo_escapes(fields[5]);
        mount.filesystem = decode_mountinfo_escapes(fields[separator_index + 1]);
        mount.source = decode_mountinfo_escapes(fields[separator_index + 2]);
        if (mount.mount_point.empty())
        {
            continue;
        }

        struct statvfs stats{};
        if (statvfs(mount.mount_point.c_str(), &stats) != 0)
        {
            continue;
        }
        uint64_t const fragment_size =
                stats.f_frsize == 0 ? static_cast<uint64_t>(stats.f_bsize) : static_cast<uint64_t>(stats.f_frsize);
        mount.total_bytes = static_cast<uint64_t>(stats.f_blocks) * fragment_size;
        auto const free_bytes = static_cast<uint64_t>(stats.f_bfree) * fragment_size;
        mount.available_bytes = static_cast<uint64_t>(stats.f_bavail) * fragment_size;
        mount.used_bytes = mount.total_bytes > free_bytes ? mount.total_bytes - free_bytes : 0;
        if (mount.total_bytes > 0)
        {
            mount.used_percent =
                    (static_cast<double>(mount.used_bytes) / static_cast<double>(mount.total_bytes)) * 100.0;
        }
        mounts.push_back(std::move(mount));
    }

    std::stable_sort(mounts.begin(), mounts.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.used_percent != rhs.used_percent)
        {
            return lhs.used_percent > rhs.used_percent;
        }
        return lhs.mount_point < rhs.mount_point;
    });
    return mounts;
}

std::vector<NetworkInterfaceSample> SysfsProvider::read_networks() const
{
    std::vector<NetworkInterfaceSample> networks;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(sys_root_ / "class" / "net", ec))
    {
        NetworkInterfaceSample net;
        net.name = entry.path().filename().string();
        auto const stats = entry.path() / "statistics";
        net.rx_bytes = read_stat_file(stats / "rx_bytes");
        net.tx_bytes = read_stat_file(stats / "tx_bytes");
        net.rx_packets = read_stat_file(stats / "rx_packets");
        net.tx_packets = read_stat_file(stats / "tx_packets");
        auto const operstate =
                linux_helpers::trim(linux_helpers::read_text_file(entry.path() / "operstate").value_or(""));
        net.up = operstate == "up" || operstate == "unknown";
        networks.push_back(std::move(net));
    }
    return networks;
}

std::chrono::seconds SysfsProvider::read_uptime() const
{
    std::ifstream in(proc_root_ / "uptime");
    double seconds = 0.0;
    in >> seconds;
    return std::chrono::seconds(static_cast<int64_t>(seconds));
}

std::string SysfsProvider::read_kernel_release() const
{
    utsname uts{};
    if (uname(&uts) != 0)
    {
        return {};
    }
    return uts.release;
}

std::string SysfsProvider::read_distro() const
{
    auto const lines = linux_helpers::read_lines("/etc/os-release");
    for (auto const& line : lines)
    {
        if (!line.starts_with("PRETTY_NAME="))
        {
            continue;
        }
        auto value = line.substr(std::string("PRETTY_NAME=").size());
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        {
            value = value.substr(1, value.size() - 2);
        }
        return value;
    }
    return "Linux";
}

} // namespace lt
