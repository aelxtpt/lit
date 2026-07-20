#pragma once

#include "model/Snapshot.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace lt
{

struct MenuBarHistorySample
{
    std::chrono::steady_clock::time_point at;
    double primary = 0.0;
    double secondary = 0.0;
};

struct MenuBarProcessMetric
{
    Pid pid = 0;
    std::string name;
    double cpu_percent = 0.0;
    uint64_t memory_bytes = 0;
};

struct MenuBarNetworkMetric
{
    std::string name;
    double rx_bytes_per_sec = 0.0;
    double tx_bytes_per_sec = 0.0;
    bool up = false;
};

struct MenuBarGpuMetric
{
    std::string card;
    std::string vendor;
    std::string device;
    std::string driver;
    double usage_percent = 0.0;
    bool usage_available = false;
    uint64_t memory_used_bytes = 0;
    uint64_t memory_total_bytes = 0;
};

struct MenuBarMetrics
{
    bool has_snapshot = false;
    std::string target_label;
    std::chrono::steady_clock::time_point received_at;
    double cpu_percent = 0.0;
    double cpu_user_percent = 0.0;
    double cpu_system_percent = 0.0;
    std::size_t process_count = 0;
    double memory_percent = 0.0;
    uint64_t memory_used_bytes = 0;
    uint64_t memory_available_bytes = 0;
    uint64_t memory_cached_bytes = 0;
    uint64_t memory_total_bytes = 0;
    std::optional<double> gpu_percent;
    double network_rx_bytes_per_sec = 0.0;
    double network_tx_bytes_per_sec = 0.0;
    std::vector<MenuBarProcessMetric> top_cpu_processes;
    std::vector<MenuBarProcessMetric> top_memory_processes;
    std::vector<MenuBarNetworkMetric> network_interfaces;
    std::vector<MenuBarGpuMetric> gpus;
    std::vector<MenuBarHistorySample> cpu_history;
    std::vector<MenuBarHistorySample> memory_history;
    std::vector<MenuBarHistorySample> gpu_history;
    std::vector<MenuBarHistorySample> network_history;
};

class MenuBarMetricsTracker
{
public:
    explicit MenuBarMetricsTracker(bool derive_remote_process_cpu = false);

    MenuBarMetrics const& update(SystemSnapshot const& snapshot,
                                 std::string target_label,
                                 std::chrono::steady_clock::time_point received_at =
                                         std::chrono::steady_clock::now());
    [[nodiscard]] MenuBarMetrics const& metrics() const;

private:
    struct PreviousProcess
    {
        uint64_t cpu_ticks = 0;
        uint64_t start_time_ticks = 0;
    };

    struct PreviousNetwork
    {
        uint64_t rx_bytes = 0;
        uint64_t tx_bytes = 0;
    };

    bool derive_remote_process_cpu_ = false;
    std::optional<CpuCoreSample> previous_cpu_;
    std::optional<std::chrono::steady_clock::time_point> previous_received_at_;
    std::unordered_map<Pid, PreviousProcess> previous_processes_;
    std::unordered_map<std::string, PreviousNetwork> previous_networks_;
    MenuBarMetrics metrics_;
};

} // namespace lt
