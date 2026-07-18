#pragma once

#include "model/Types.hpp"

#include <cstdint>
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

[[nodiscard]] std::string mac_thread_state_name(int state);
[[nodiscard]] ThreadInfo mac_thread_info_from_properties(MacThreadProperties const& properties);

class MacProcessDetailsProvider
{
public:
    [[nodiscard]] std::vector<ThreadInfo> read_threads(Pid pid) const;
};

} // namespace lt
