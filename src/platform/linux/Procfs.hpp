#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace lt
{

struct ProcStatFields
{
    Pid pid = 0;
    std::string comm;
    char state = '?';
    Pid ppid = 0;
    uint64_t utime = 0;
    uint64_t stime = 0;
    int priority = 0;
    int nice = 0;
    int threads = 0;
    uint64_t start_time = 0;
    int processor = -1;
};

std::optional<ProcStatFields> parse_proc_stat_line(std::string_view line);
std::unordered_map<std::string, std::string> parse_key_value_lines(std::vector<std::string> const& lines);
std::optional<MemoryMapInfo> parse_memory_map_line(std::string_view line);

class ProcfsProvider
{
public:
    explicit ProcfsProvider(std::filesystem::path proc_root = "/proc");

    [[nodiscard]] std::vector<ProcessInfo> list_processes() const;
    [[nodiscard]] std::optional<ProcessInfo> read_process(Pid pid) const;
    [[nodiscard]] ProcessDetails read_process_details(Pid pid) const;
    [[nodiscard]] uint64_t read_total_cpu_ticks() const;
    [[nodiscard]] long clock_ticks_per_second() const;
    [[nodiscard]] int online_cpu_count() const;

private:
    [[nodiscard]] std::filesystem::path pid_path(Pid pid) const;
    [[nodiscard]] std::string read_cmdline(Pid pid) const;
    [[nodiscard]] std::map<std::string, std::string> read_environment(Pid pid) const;
    [[nodiscard]] std::vector<FileDescriptorInfo> read_fds(Pid pid) const;
    [[nodiscard]] std::vector<MemoryMapInfo> read_maps(Pid pid) const;
    [[nodiscard]] std::vector<ThreadInfo> read_threads(Pid pid) const;
    [[nodiscard]] NamespaceInfo read_namespaces(Pid pid) const;
    [[nodiscard]] CgroupInfo read_cgroups(Pid pid) const;
    [[nodiscard]] CredentialsInfo read_credentials(std::unordered_map<std::string, std::string> const& status) const;

    std::filesystem::path proc_root_;
};

} // namespace lt
