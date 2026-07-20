#include "Test.hpp"
#include "gui/MenuBarMetrics.hpp"

#include <chrono>
#include <cmath>

namespace lt::test
{
namespace
{

using Clock = std::chrono::steady_clock;

SystemSnapshot sample(uint64_t cpu_user,
                      uint64_t cpu_system,
                      uint64_t cpu_idle,
                      uint64_t network_rx,
                      uint64_t network_tx)
{
    SystemSnapshot snapshot;
    snapshot.performance.cpus.push_back(CpuCoreSample{
            .id = "cpu", .user = cpu_user, .system = cpu_system, .idle = cpu_idle});
    snapshot.performance.memory.total_bytes = 1000;
    snapshot.performance.memory.available_bytes = 400;
    snapshot.performance.memory.cached_bytes = 200;
    snapshot.performance.networks.push_back(NetworkInterfaceSample{
            .name = "en0", .rx_bytes = network_rx, .tx_bytes = network_tx, .up = true});
    snapshot.performance.gpus.push_back(GpuSample{.card = "gpu0",
                                                   .vendor = "Apple",
                                                   .device = "M4",
                                                   .usage_percent = 77.0,
                                                   .usage_available = true});

    ProcessRow first;
    first.info.pid = 10;
    first.info.name = "first";
    first.info.start_time_ticks = 1;
    first.info.total_cpu_ticks = cpu_user / 2;
    first.metrics.rss_bytes = 100;
    snapshot.processes.push_back(first);

    ProcessRow second;
    second.info.pid = 20;
    second.info.name = "second";
    second.info.start_time_ticks = 2;
    second.info.total_cpu_ticks = cpu_system;
    second.metrics.rss_bytes = 300;
    snapshot.processes.push_back(second);
    return snapshot;
}

bool near(double value, double expected)
{
    return std::abs(value - expected) < 0.001;
}

void derives_remote_cpu_memory_gpu_and_network_metrics()
{
    MenuBarMetricsTracker tracker(true);
    auto const start = Clock::time_point(std::chrono::seconds(100));
    (void)tracker.update(sample(100, 50, 850, 100, 200), "ssh://demo", start);
    auto const& metrics = tracker.update(sample(140, 70, 890, 300, 300),
                                         "ssh://demo",
                                         start + std::chrono::seconds(2));

    require(near(metrics.cpu_percent, 60.0), "aggregate CPU mismatch");
    require(near(metrics.cpu_user_percent, 40.0), "user CPU mismatch");
    require(near(metrics.cpu_system_percent, 20.0), "system CPU mismatch");
    require(near(metrics.memory_percent, 60.0), "memory percent mismatch");
    require(metrics.memory_used_bytes == 600, "memory used mismatch");
    require(metrics.gpu_percent && near(*metrics.gpu_percent, 77.0), "GPU percent mismatch");
    require(near(metrics.network_rx_bytes_per_sec, 100.0), "network RX rate mismatch");
    require(near(metrics.network_tx_bytes_per_sec, 50.0), "network TX rate mismatch");
    require(metrics.top_cpu_processes.size() == 2 && metrics.top_cpu_processes.front().pid == 10,
            "top CPU ordering mismatch");
    require(metrics.top_memory_processes.size() == 2 && metrics.top_memory_processes.front().pid == 20,
            "top memory ordering mismatch");
}

void handles_counter_resets_and_disappearing_rows()
{
    MenuBarMetricsTracker tracker(true);
    auto const start = Clock::time_point(std::chrono::seconds(200));
    (void)tracker.update(sample(100, 50, 850, 500, 500), "local", start);

    auto reset = sample(10, 5, 85, 5, 7);
    reset.processes.resize(1);
    auto const& metrics = tracker.update(reset, "local", start + std::chrono::seconds(1));

    require(near(metrics.network_rx_bytes_per_sec, 0.0), "reset RX should be zero");
    require(near(metrics.network_tx_bytes_per_sec, 0.0), "reset TX should be zero");
    require(metrics.top_cpu_processes.size() == 1, "disappeared process should be removed");
}

void limits_history_to_two_minutes()
{
    MenuBarMetricsTracker tracker;
    auto const start = Clock::time_point(std::chrono::seconds(300));
    for (int index = 0; index <= 130; ++index)
    {
        auto snapshot = sample(static_cast<uint64_t>(100 + index), 50, 850, 100, 100);
        (void)tracker.update(snapshot, "local", start + std::chrono::seconds(index));
    }

    auto const& history = tracker.metrics().cpu_history;
    require(!history.empty(), "CPU history should not be empty");
    require(history.front().at >= start + std::chrono::seconds(10), "CPU history exceeded two minutes");
}

void leaves_gpu_usage_unavailable_without_a_valid_counter()
{
    auto snapshot = sample(100, 50, 850, 100, 100);
    snapshot.performance.gpus[0].usage_available = false;

    MenuBarMetricsTracker tracker;
    auto const& metrics = tracker.update(snapshot, "local", Clock::time_point(std::chrono::seconds(500)));
    require(!metrics.gpu_percent, "unavailable GPU usage should not produce a percentage");
    require(metrics.gpu_history.empty(), "unavailable GPU usage should not enter history");
}

} // namespace

void menu_bar_metrics_tests(std::vector<Case>& cases)
{
    cases.push_back({"menu bar derives remote metrics", derives_remote_cpu_memory_gpu_and_network_metrics});
    cases.push_back({"menu bar handles counter resets", handles_counter_resets_and_disappearing_rows});
    cases.push_back({"menu bar limits history", limits_history_to_two_minutes});
    cases.push_back({"menu bar handles unavailable gpu usage", leaves_gpu_usage_unavailable_without_a_valid_counter});
}

} // namespace lt::test
