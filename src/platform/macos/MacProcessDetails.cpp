#include "platform/macos/MacProcessDetails.hpp"

#include <algorithm>
#include <cstring>
#include <libproc.h>
#include <limits>
#include <map>
#include <mach/vm_prot.h>
#include <optional>
#include <sys/proc_info.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <vector>

namespace lt
{
namespace
{

constexpr double thread_cpu_usage_scale = 1000.0;
constexpr std::size_t max_thread_id_capacity = 65536;
constexpr std::size_t max_memory_regions = 262144;

std::string fixed_c_string(char const* value, std::size_t max_size)
{
    auto const* end = static_cast<char const*>(std::memchr(value, '\0', max_size));
    if (end == nullptr)
    {
        return std::string(value, max_size);
    }

    return std::string(value, static_cast<std::size_t>(end - value));
}

std::size_t thread_id_capacity(Pid pid)
{
    proc_taskinfo info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &info, PROC_PIDTASKINFO_SIZE);
    if (bytes != PROC_PIDTASKINFO_SIZE || info.pti_threadnum <= 0)
    {
        return 64;
    }

    return static_cast<std::size_t>(info.pti_threadnum) + 8;
}

std::vector<uint64_t> thread_ids(Pid pid)
{
    std::vector<uint64_t> ids(thread_id_capacity(pid));
    while (true)
    {
        auto const buffer_size = static_cast<int>(ids.size() * sizeof(uint64_t));
        int const bytes = proc_pidinfo(pid, PROC_PIDLISTTHREADS, 0, ids.data(), buffer_size);
        if (bytes <= 0)
        {
            return {};
        }

        auto const count = static_cast<std::size_t>(bytes) / sizeof(uint64_t);
        if (count < ids.size())
        {
            ids.resize(count);
            return ids;
        }

        if (ids.size() >= max_thread_id_capacity)
        {
            ids.resize(count);
            return ids;
        }

        ids.resize(std::min(ids.size() * 2, max_thread_id_capacity));
    }
}

std::optional<MacThreadProperties> thread_properties(Pid pid, uint64_t thread_id)
{
    proc_threadinfo info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDTHREADINFO, thread_id, &info, PROC_PIDTHREADINFO_SIZE);
    if (bytes != PROC_PIDTHREADINFO_SIZE)
    {
        return std::nullopt;
    }

    MacThreadProperties properties;
    properties.id = thread_id;
    properties.name = fixed_c_string(info.pth_name, sizeof(info.pth_name));
    properties.run_state = info.pth_run_state;
    properties.cpu_usage_scaled = info.pth_cpu_usage;
    properties.priority = info.pth_curpri;
    return properties;
}

std::optional<MacMemoryRegionProperties> memory_region_properties(Pid pid, uint64_t address)
{
    proc_regionwithpathinfo info{};
    int const bytes = proc_pidinfo(pid, PROC_PIDREGIONPATHINFO, address, &info, PROC_PIDREGIONPATHINFO_SIZE);
    if (bytes != PROC_PIDREGIONPATHINFO_SIZE)
    {
        return std::nullopt;
    }

    MacMemoryRegionProperties properties;
    properties.address = info.prp_prinfo.pri_address;
    properties.size = info.prp_prinfo.pri_size;
    properties.protection = info.prp_prinfo.pri_protection;
    properties.offset = info.prp_prinfo.pri_offset;
    properties.inode = info.prp_vip.vip_vi.vi_stat.vst_ino;
    properties.path = fixed_c_string(info.prp_vip.vip_path, sizeof(info.prp_vip.vip_path));
    return properties;
}

Tid model_thread_id(uint64_t thread_id)
{
    if (thread_id > static_cast<uint64_t>(std::numeric_limits<Tid>::max()))
    {
        return std::numeric_limits<Tid>::max();
    }

    return static_cast<Tid>(thread_id);
}

uint64_t memory_region_end(MacMemoryRegionProperties const& properties)
{
    if (std::numeric_limits<uint64_t>::max() - properties.address < properties.size)
    {
        return std::numeric_limits<uint64_t>::max();
    }

    return properties.address + properties.size;
}

std::optional<std::size_t> nul_position(std::vector<char> const& buffer, std::size_t start)
{
    if (start >= buffer.size())
    {
        return std::nullopt;
    }

    auto const* first = buffer.data() + start;
    auto const* end = static_cast<char const*>(std::memchr(first, '\0', buffer.size() - start));
    if (end == nullptr)
    {
        return std::nullopt;
    }

    return static_cast<std::size_t>(end - buffer.data());
}

void skip_nuls(std::vector<char> const& buffer, std::size_t& position)
{
    while (position < buffer.size() && buffer[position] == '\0')
    {
        ++position;
    }
}

std::optional<int> procargs_argc(std::vector<char> const& buffer)
{
    if (buffer.size() < sizeof(int))
    {
        return std::nullopt;
    }

    int argc = 0;
    std::memcpy(&argc, buffer.data(), sizeof(argc));
    if (argc < 0)
    {
        return std::nullopt;
    }

    return argc;
}

std::vector<char> read_procargs(Pid pid)
{
    int argmax = 0;
    std::size_t argmax_size = sizeof(argmax);
    int argmax_mib[2] = {CTL_KERN, KERN_ARGMAX};
    if (sysctl(argmax_mib, 2, &argmax, &argmax_size, nullptr, 0) != 0 || argmax <= 0)
    {
        return {};
    }

    std::vector<char> buffer(static_cast<std::size_t>(argmax));
    std::size_t size = buffer.size();
    int mib[3] = {CTL_KERN, KERN_PROCARGS2, static_cast<int>(pid)};
    if (sysctl(mib, 3, buffer.data(), &size, nullptr, 0) != 0 || size == 0)
    {
        return {};
    }

    buffer.resize(size);
    return buffer;
}

} // namespace

std::string mac_thread_state_name(int state)
{
    switch (state)
    {
        case TH_STATE_RUNNING:
            return "running";
        case TH_STATE_STOPPED:
            return "stopped";
        case TH_STATE_WAITING:
            return "waiting";
        case TH_STATE_UNINTERRUPTIBLE:
            return "uninterruptible";
        case TH_STATE_HALTED:
            return "halted";
        default:
            return "unknown";
    }
}

ThreadInfo mac_thread_info_from_properties(MacThreadProperties const& properties)
{
    ThreadInfo thread;
    thread.tid = model_thread_id(properties.id);
    thread.name = properties.name.empty() ? std::to_string(properties.id) : properties.name;
    thread.state = mac_thread_state_name(properties.run_state);
    thread.cpu_percent =
            std::max(0.0, static_cast<double>(properties.cpu_usage_scaled) / thread_cpu_usage_scale * 100.0);
    thread.priority = properties.priority;
    return thread;
}

std::string mac_memory_permissions(uint32_t protection)
{
    std::string permissions;
    permissions.push_back((protection & VM_PROT_READ) != 0 ? 'r' : '-');
    permissions.push_back((protection & VM_PROT_WRITE) != 0 ? 'w' : '-');
    permissions.push_back((protection & VM_PROT_EXECUTE) != 0 ? 'x' : '-');
    return permissions;
}

MemoryMapInfo mac_memory_map_from_properties(MacMemoryRegionProperties const& properties)
{
    MemoryMapInfo map;
    map.start = properties.address;
    map.end = memory_region_end(properties);
    map.permissions = mac_memory_permissions(properties.protection);
    map.offset = properties.offset;
    map.inode = properties.inode;
    map.path = properties.path;
    return map;
}

std::map<std::string, std::string> mac_environment_from_procargs(std::vector<char> const& buffer)
{
    std::map<std::string, std::string> environment;
    auto const argc = procargs_argc(buffer);
    if (!argc)
    {
        return environment;
    }

    std::size_t position = sizeof(int);
    auto executable_end = nul_position(buffer, position);
    if (!executable_end)
    {
        return environment;
    }

    position = *executable_end + 1;
    skip_nuls(buffer, position);

    for (int index = 0; index < *argc; ++index)
    {
        auto arg_end = nul_position(buffer, position);
        if (!arg_end)
        {
            return {};
        }

        position = *arg_end + 1;
    }

    skip_nuls(buffer, position);

    while (position < buffer.size())
    {
        auto item_end = nul_position(buffer, position);
        if (!item_end || *item_end == position)
        {
            break;
        }

        std::string item(buffer.data() + position, *item_end - position);
        auto const equals = item.find('=');
        if (equals != std::string::npos)
        {
            environment.emplace(item.substr(0, equals), item.substr(equals + 1));
        }

        position = *item_end + 1;
    }

    return environment;
}

MacProcessIoCounters mac_process_io_counters(uint64_t read_bytes, uint64_t write_bytes)
{
    MacProcessIoCounters counters;
    counters.read_bytes = read_bytes;
    counters.write_bytes = write_bytes;
    return counters;
}

std::vector<ThreadInfo> MacProcessDetailsProvider::read_threads(Pid pid) const
{
    std::vector<ThreadInfo> threads;
    for (uint64_t const id : thread_ids(pid))
    {
        auto properties = thread_properties(pid, id);
        if (!properties)
        {
            continue;
        }

        threads.push_back(mac_thread_info_from_properties(*properties));
    }

    std::sort(threads.begin(), threads.end(), [](auto const& lhs, auto const& rhs) {
        return lhs.tid < rhs.tid;
    });
    return threads;
}

std::vector<MemoryMapInfo> MacProcessDetailsProvider::read_maps(Pid pid) const
{
    std::vector<MemoryMapInfo> maps;
    uint64_t address = 0;
    for (std::size_t count = 0; count < max_memory_regions; ++count)
    {
        auto properties = memory_region_properties(pid, address);
        if (!properties || properties->size == 0)
        {
            break;
        }

        maps.push_back(mac_memory_map_from_properties(*properties));

        auto const next = memory_region_end(*properties);
        if (next <= address)
        {
            break;
        }

        address = next;
    }

    return maps;
}

std::map<std::string, std::string> MacProcessDetailsProvider::read_environment(Pid pid) const
{
    return mac_environment_from_procargs(read_procargs(pid));
}

std::optional<MacProcessIoCounters> MacProcessDetailsProvider::read_io_counters(Pid pid) const
{
    rusage_info_current usage{};
    if (proc_pid_rusage(pid, RUSAGE_INFO_CURRENT, reinterpret_cast<rusage_info_t*>(&usage)) != 0)
    {
        return std::nullopt;
    }

    return mac_process_io_counters(usage.ri_diskio_bytesread, usage.ri_diskio_byteswritten);
}

} // namespace lt
