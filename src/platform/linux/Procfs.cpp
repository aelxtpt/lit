#include "platform/linux/Procfs.hpp"

#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Netlink.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <pwd.h>
#include <sstream>
#include <string_view>
#include <sys/types.h>
#include <unistd.h>

namespace lt
{

namespace
{

uint64_t kib_to_bytes(std::string_view value)
{
    auto const fields = linux_helpers::split_ws(value);
    if (fields.empty())
    {
        return 0;
    }
    return linux_helpers::parse_u64(fields.front()).value_or(0) * 1024ULL;
}

std::string uid_to_user(uint32_t uid)
{
    if (passwd* pw = getpwuid(uid))
    {
        return pw->pw_name;
    }
    return std::to_string(uid);
}

std::vector<uint32_t> parse_id_line(std::unordered_map<std::string, std::string> const& status, std::string const& key)
{
    std::vector<uint32_t> out;
    auto const it = status.find(key);
    if (it == status.end())
    {
        return out;
    }
    for (auto const& part : linux_helpers::split_ws(it->second))
    {
        out.push_back(static_cast<uint32_t>(linux_helpers::parse_u64(part).value_or(0)));
    }
    return out;
}

bool is_pid_dir(std::filesystem::directory_entry const& entry)
{
    if (!entry.is_directory())
    {
        return false;
    }
    auto const name = entry.path().filename().string();
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); });
}

std::string fd_kind(std::string const& target)
{
    if (target.starts_with("socket:["))
    {
        return "socket";
    }
    if (target.starts_with("pipe:["))
    {
        return "pipe";
    }
    if (target.starts_with("anon_inode:"))
    {
        return "anon_inode";
    }
    if (target.starts_with("/"))
    {
        return "file";
    }
    return "other";
}

} // namespace

std::optional<ProcStatFields> parse_proc_stat_line(std::string_view line)
{
    auto const open = line.find('(');
    auto const close = line.rfind(')');
    if (open == std::string_view::npos || close == std::string_view::npos || close <= open)
    {
        return std::nullopt;
    }

    auto pid = linux_helpers::parse_i64(line.substr(0, open - 1));
    if (!pid)
    {
        return std::nullopt;
    }

    ProcStatFields fields;
    fields.pid = static_cast<Pid>(*pid);
    fields.comm = std::string(line.substr(open + 1, close - open - 1));

    auto const tail = line.substr(close + 2);
    auto const values = linux_helpers::split_ws(tail);
    if (values.size() < 20)
    {
        return std::nullopt;
    }

    fields.state = values[0].empty() ? '?' : values[0][0];
    fields.ppid = static_cast<Pid>(linux_helpers::parse_i64(values[1]).value_or(0));
    fields.utime = linux_helpers::parse_u64(values[11]).value_or(0);
    fields.stime = linux_helpers::parse_u64(values[12]).value_or(0);
    fields.priority = static_cast<int>(linux_helpers::parse_i64(values[15]).value_or(0));
    fields.nice = static_cast<int>(linux_helpers::parse_i64(values[16]).value_or(0));
    fields.threads = static_cast<int>(linux_helpers::parse_i64(values[17]).value_or(0));
    fields.start_time = linux_helpers::parse_u64(values[19]).value_or(0);
    if (values.size() > 36)
    {
        fields.processor = static_cast<int>(linux_helpers::parse_i64(values[36]).value_or(-1));
    }
    return fields;
}

std::unordered_map<std::string, std::string> parse_key_value_lines(std::vector<std::string> const& lines)
{
    std::unordered_map<std::string, std::string> out;
    for (auto const& line : lines)
    {
        auto const colon = line.find(':');
        if (colon == std::string::npos)
        {
            continue;
        }
        out.emplace(line.substr(0, colon), linux_helpers::trim(line.substr(colon + 1)));
    }
    return out;
}

std::optional<MemoryMapInfo> parse_memory_map_line(std::string_view line)
{
    std::istringstream stream{std::string(line)};
    std::string range;
    MemoryMapInfo map;
    if (!(stream >> range >> map.permissions))
    {
        return std::nullopt;
    }
    std::string offset;
    if (!(stream >> offset >> map.device >> map.inode))
    {
        return std::nullopt;
    }

    auto const dash = range.find('-');
    if (dash == std::string::npos)
    {
        return std::nullopt;
    }
    map.start = linux_helpers::parse_u64(std::string_view(range).substr(0, dash), 16).value_or(0);
    map.end = linux_helpers::parse_u64(std::string_view(range).substr(dash + 1), 16).value_or(0);
    map.offset = linux_helpers::parse_u64(offset, 16).value_or(0);

    std::string rest;
    std::getline(stream, rest);
    map.path = linux_helpers::trim(rest);
    return map;
}

ProcfsProvider::ProcfsProvider(std::filesystem::path proc_root) : proc_root_(std::move(proc_root)) {}

std::filesystem::path ProcfsProvider::pid_path(Pid pid) const
{
    return proc_root_ / std::to_string(pid);
}

std::vector<ProcessInfo> ProcfsProvider::list_processes() const
{
    std::vector<ProcessInfo> processes;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(proc_root_, ec))
    {
        if (!is_pid_dir(entry))
        {
            continue;
        }
        auto const pid = static_cast<Pid>(std::stoi(entry.path().filename().string()));
        if (auto process = read_process(pid))
        {
            processes.push_back(std::move(*process));
        }
    }
    std::sort(processes.begin(), processes.end(), [](auto const& lhs, auto const& rhs) { return lhs.pid < rhs.pid; });
    return processes;
}

std::optional<ProcessInfo> ProcfsProvider::read_process(Pid pid) const
{
    auto const base = pid_path(pid);
    auto const stat_text = linux_helpers::read_text_file(base / "stat");
    if (!stat_text)
    {
        return std::nullopt;
    }
    auto const stat = parse_proc_stat_line(*stat_text);
    if (!stat)
    {
        return std::nullopt;
    }

    auto const status = parse_key_value_lines(linux_helpers::read_lines(base / "status"));
    ProcessInfo process;
    process.pid = pid;
    process.ppid = stat->ppid;
    process.name = status.contains("Name") ? status.at("Name") : stat->comm;
    process.state = std::string(1, stat->state);
    process.total_cpu_ticks = stat->utime + stat->stime;
    process.start_time_ticks = stat->start_time;
    process.priority = stat->priority;
    process.nice = stat->nice;
    process.thread_count = stat->threads;
    process.last_cpu = stat->processor;
    process.command = read_cmdline(pid);
    process.exe_path = linux_helpers::read_symlink_string(base / "exe");
    process.cwd = linux_helpers::read_symlink_string(base / "cwd");
    process.rss_bytes = status.contains("VmRSS") ? kib_to_bytes(status.at("VmRSS")) : 0;
    process.vms_bytes = status.contains("VmSize") ? kib_to_bytes(status.at("VmSize")) : 0;
    process.swap_bytes = status.contains("VmSwap") ? kib_to_bytes(status.at("VmSwap")) : 0;
    process.is_kernel_thread = process.command.empty() && process.exe_path.empty();

    auto const uids = parse_id_line(status, "Uid");
    auto const gids = parse_id_line(status, "Gid");
    if (!uids.empty())
    {
        process.uid = uids[0];
        process.user = uid_to_user(process.uid);
    }
    if (!gids.empty())
    {
        process.gid = gids[0];
    }

    if (auto const io = parse_key_value_lines(linux_helpers::read_lines(base / "io")); !io.empty())
    {
        if (io.contains("read_bytes"))
        {
            process.read_bytes = linux_helpers::parse_u64(io.at("read_bytes")).value_or(0);
        }
        if (io.contains("write_bytes"))
        {
            process.write_bytes = linux_helpers::parse_u64(io.at("write_bytes")).value_or(0);
        }
    }

    std::error_code fd_ec;
    for (auto const& ignored : std::filesystem::directory_iterator(base / "fd", fd_ec))
    {
        (void)ignored;
        ++process.fd_count;
    }

    return process;
}

ProcessDetails ProcfsProvider::read_process_details(Pid pid) const
{
    ProcessDetails details;
    if (auto process = read_process(pid))
    {
        details.info = std::move(*process);
    }
    else
    {
        details.info.pid = pid;
    }

    auto const status = parse_key_value_lines(linux_helpers::read_lines(pid_path(pid) / "status"));
    if (details.info.ppid > 0)
    {
        details.parent = read_process(details.info.ppid);
    }
    for (auto process : list_processes())
    {
        if (process.ppid == pid && process.pid != pid)
        {
            details.children.push_back(std::move(process));
        }
    }
    details.threads = read_threads(pid);
    details.fds = read_fds(pid);
    details.maps = read_maps(pid);
    details.environment = read_environment(pid);
    details.credentials = read_credentials(status);
    details.namespaces = read_namespaces(pid);
    details.cgroup = read_cgroups(pid);
    details.sockets = NetworkProvider(proc_root_).list_process_sockets(pid);
    return details;
}

uint64_t ProcfsProvider::read_total_cpu_ticks() const
{
    std::ifstream in(proc_root_ / "stat");
    std::string cpu;
    uint64_t value = 0;
    uint64_t total = 0;
    if (!(in >> cpu) || cpu != "cpu")
    {
        return 0;
    }
    while (in >> value)
    {
        total += value;
    }
    return total;
}

long ProcfsProvider::clock_ticks_per_second() const
{
    auto const ticks = sysconf(_SC_CLK_TCK);
    return ticks > 0 ? ticks : 100;
}

int ProcfsProvider::online_cpu_count() const
{
    auto const cpus = sysconf(_SC_NPROCESSORS_ONLN);
    return cpus > 0 ? static_cast<int>(cpus) : 1;
}

std::string ProcfsProvider::read_cmdline(Pid pid) const
{
    auto text = linux_helpers::read_text_file(pid_path(pid) / "cmdline");
    if (!text)
    {
        return {};
    }
    std::replace(text->begin(), text->end(), '\0', ' ');
    return linux_helpers::trim(*text);
}

std::map<std::string, std::string> ProcfsProvider::read_environment(Pid pid) const
{
    std::map<std::string, std::string> env;
    auto const text = linux_helpers::read_text_file(pid_path(pid) / "environ");
    if (!text)
    {
        return env;
    }
    std::size_t start = 0;
    while (start < text->size())
    {
        auto const end = text->find('\0', start);
        auto const item = text->substr(start, end == std::string::npos ? std::string::npos : end - start);
        auto const equals = item.find('=');
        if (equals != std::string::npos)
        {
            env.emplace(item.substr(0, equals), item.substr(equals + 1));
        }
        if (end == std::string::npos)
        {
            break;
        }
        start = end + 1;
    }
    return env;
}

std::vector<FileDescriptorInfo> ProcfsProvider::read_fds(Pid pid) const
{
    std::vector<FileDescriptorInfo> fds;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(pid_path(pid) / "fd", ec))
    {
        auto const name = entry.path().filename().string();
        auto fd_number = linux_helpers::parse_i64(name);
        if (!fd_number)
        {
            continue;
        }
        FileDescriptorInfo info;
        info.fd = static_cast<int>(*fd_number);
        info.target = linux_helpers::read_symlink_string(entry.path());
        info.kind = fd_kind(info.target);
        fds.push_back(std::move(info));
    }
    std::sort(fds.begin(), fds.end(), [](auto const& lhs, auto const& rhs) { return lhs.fd < rhs.fd; });
    return fds;
}

std::vector<MemoryMapInfo> ProcfsProvider::read_maps(Pid pid) const
{
    std::vector<MemoryMapInfo> maps;
    for (auto const& line : linux_helpers::read_lines(pid_path(pid) / "maps"))
    {
        if (auto map = parse_memory_map_line(line))
        {
            maps.push_back(std::move(*map));
        }
    }
    return maps;
}

std::vector<ThreadInfo> ProcfsProvider::read_threads(Pid pid) const
{
    std::vector<ThreadInfo> threads;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(pid_path(pid) / "task", ec))
    {
        if (!is_pid_dir(entry))
        {
            continue;
        }
        auto const tid = static_cast<Tid>(std::stoll(entry.path().filename().string()));
        auto const status = parse_key_value_lines(linux_helpers::read_lines(entry.path() / "status"));
        auto const stat_text = linux_helpers::read_text_file(entry.path() / "stat");
        ThreadInfo thread;
        thread.tid = tid;
        thread.name = status.contains("Name") ? status.at("Name") : std::to_string(tid);
        thread.state = status.contains("State") ? status.at("State") : "";
        if (stat_text)
        {
            if (auto const stat = parse_proc_stat_line(*stat_text))
            {
                thread.priority = stat->priority;
                thread.nice = stat->nice;
            }
        }
        threads.push_back(std::move(thread));
    }
    std::sort(threads.begin(), threads.end(), [](auto const& lhs, auto const& rhs) { return lhs.tid < rhs.tid; });
    return threads;
}

NamespaceInfo ProcfsProvider::read_namespaces(Pid pid) const
{
    NamespaceInfo info;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(pid_path(pid) / "ns", ec))
    {
        info.links.emplace(entry.path().filename().string(), linux_helpers::read_symlink_string(entry.path()));
    }
    return info;
}

CgroupInfo ProcfsProvider::read_cgroups(Pid pid) const
{
    CgroupInfo info;
    info.entries = linux_helpers::read_lines(pid_path(pid) / "cgroup");
    return info;
}

CredentialsInfo ProcfsProvider::read_credentials(std::unordered_map<std::string, std::string> const& status) const
{
    CredentialsInfo credentials;
    auto const uids = parse_id_line(status, "Uid");
    auto const gids = parse_id_line(status, "Gid");
    if (uids.size() >= 4)
    {
        credentials.real_uid = uids[0];
        credentials.effective_uid = uids[1];
        credentials.saved_uid = uids[2];
        credentials.fs_uid = uids[3];
    }
    if (gids.size() >= 4)
    {
        credentials.real_gid = gids[0];
        credentials.effective_gid = gids[1];
        credentials.saved_gid = gids[2];
        credentials.fs_gid = gids[3];
    }
    if (status.contains("CapEff"))
    {
        credentials.capabilities_effective = status.at("CapEff");
    }
    if (status.contains("CapPrm"))
    {
        credentials.capabilities_permitted = status.at("CapPrm");
    }
    if (status.contains("Seccomp"))
    {
        credentials.seccomp = status.at("Seccomp");
    }
    if (status.contains("NoNewPrivs"))
    {
        credentials.no_new_privs = status.at("NoNewPrivs");
    }
    return credentials;
}

} // namespace lt
