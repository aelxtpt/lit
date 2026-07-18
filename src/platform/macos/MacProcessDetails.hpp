#pragma once

#include "model/Types.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lt
{

struct MacThreadProperties
{
    uint64_t id = 0;
    std::string name;
    int run_state = 0;
    int cpu_usage_scaled = 0;
    int priority = 0;
};

struct MacMemoryRegionProperties
{
    uint64_t address = 0;
    uint64_t size = 0;
    uint32_t protection = 0;
    uint64_t offset = 0;
    uint64_t inode = 0;
    std::string path;
};

struct MacProcessIoCounters
{
    uint64_t read_bytes = 0;
    uint64_t write_bytes = 0;
};

[[nodiscard]] std::string mac_thread_state_name(int state);
[[nodiscard]] ThreadInfo mac_thread_info_from_properties(MacThreadProperties const& properties);
[[nodiscard]] std::string mac_memory_permissions(uint32_t protection);
[[nodiscard]] MemoryMapInfo mac_memory_map_from_properties(MacMemoryRegionProperties const& properties);
[[nodiscard]] std::map<std::string, std::string> mac_environment_from_procargs(std::vector<char> const& buffer);
[[nodiscard]] MacProcessIoCounters mac_process_io_counters(uint64_t read_bytes, uint64_t write_bytes);

class MacProcessDetailsProvider
{
public:
    [[nodiscard]] std::vector<ThreadInfo> read_threads(Pid pid) const;
    [[nodiscard]] std::vector<MemoryMapInfo> read_maps(Pid pid) const;
    [[nodiscard]] std::map<std::string, std::string> read_environment(Pid pid) const;
    [[nodiscard]] std::optional<MacProcessIoCounters> read_io_counters(Pid pid) const;
};

} // namespace lt
