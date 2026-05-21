#pragma once

#include "model/Types.hpp"

#include <chrono>
#include <vector>

namespace lt
{

struct SystemSnapshot
{
    std::chrono::steady_clock::time_point at;
    std::vector<ProcessRow> processes;
    PerformanceSnapshot performance;
    std::vector<ServiceUnit> services;
    std::vector<StartupEntry> startup_entries;
    std::vector<SocketInfo> connections;
    BpfRuntimeStatus bpf;
    std::vector<ProcessEvent> process_events;
};

} // namespace lt
