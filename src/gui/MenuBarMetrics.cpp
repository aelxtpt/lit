#include "gui/MenuBarMetrics.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace lt
{
namespace
{

constexpr auto history_window = std::chrono::minutes(2);
constexpr std::size_t max_history_samples = 600;
constexpr std::size_t top_row_count = 5;

uint64_t cpu_total(CpuCoreSample const& cpu)
{
    return cpu.user + cpu.nice + cpu.system + cpu.idle + cpu.iowait + cpu.irq + cpu.softirq + cpu.steal;
}

CpuCoreSample const* aggregate_cpu(PerformanceSnapshot const& performance)
{
    auto const match = std::find_if(performance.cpus.begin(), performance.cpus.end(), [](auto const& cpu) {
        return cpu.id == "cpu";
    });
    if (match != performance.cpus.end())
    {
        return &*match;
    }
    return performance.cpus.empty() ? nullptr : &performance.cpus.front();
}

double percent(uint64_t value, uint64_t total)
{
    if (total == 0)
    {
        return 0.0;
    }
    return std::clamp((static_cast<double>(value) / static_cast<double>(total)) * 100.0, 0.0, 100.0);
}

double rate(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0.0;
    }
    return static_cast<double>(current - previous) / elapsed.count();
}

void push_history(std::vector<MenuBarHistorySample>& history,
                  MenuBarHistorySample sample,
                  std::chrono::steady_clock::time_point now)
{
    history.push_back(sample);
    auto const cutoff = now - history_window;
    auto const first_kept = std::lower_bound(history.begin(), history.end(), cutoff, [](auto const& value, auto time) {
        return value.at < time;
    });
    history.erase(history.begin(), first_kept);

    if (history.size() > max_history_samples)
    {
        history.erase(history.begin(),
                      history.begin() + static_cast<std::ptrdiff_t>(history.size() - max_history_samples));
    }
}

template <typename Compare> void keep_top_processes(std::vector<MenuBarProcessMetric>& rows, Compare compare)
{
    std::sort(rows.begin(), rows.end(), compare);
    if (rows.size() > top_row_count)
    {
        rows.resize(top_row_count);
    }
}

} // namespace

MenuBarMetricsTracker::MenuBarMetricsTracker(bool derive_remote_process_cpu)
    : derive_remote_process_cpu_(derive_remote_process_cpu)
{
}

MenuBarMetrics const& MenuBarMetricsTracker::update(SystemSnapshot const& snapshot,
                                                    std::string target_label,
                                                    std::chrono::steady_clock::time_point received_at)
{
    metrics_.has_snapshot = true;
    metrics_.target_label = std::move(target_label);
    metrics_.received_at = received_at;
    metrics_.process_count = snapshot.processes.size();

    uint64_t aggregate_cpu_delta = 0;
    auto const* cpu = aggregate_cpu(snapshot.performance);
    if (cpu != nullptr)
    {
        metrics_.cpu_percent = std::clamp(cpu->usage_percent, 0.0, 100.0);

        if (previous_cpu_)
        {
            uint64_t const current_total = cpu_total(*cpu);
            uint64_t const previous_total = cpu_total(*previous_cpu_);
            if (current_total >= previous_total && cpu->idle >= previous_cpu_->idle &&
                cpu->iowait >= previous_cpu_->iowait && cpu->user >= previous_cpu_->user &&
                cpu->nice >= previous_cpu_->nice && cpu->system >= previous_cpu_->system &&
                cpu->irq >= previous_cpu_->irq && cpu->softirq >= previous_cpu_->softirq)
            {
                aggregate_cpu_delta = current_total - previous_total;
                uint64_t const idle_delta = (cpu->idle - previous_cpu_->idle) +
                                            (cpu->iowait - previous_cpu_->iowait);
                uint64_t const user_delta = (cpu->user - previous_cpu_->user) +
                                            (cpu->nice - previous_cpu_->nice);
                uint64_t const system_delta = (cpu->system - previous_cpu_->system) +
                                              (cpu->irq - previous_cpu_->irq) +
                                              (cpu->softirq - previous_cpu_->softirq);

                metrics_.cpu_percent = aggregate_cpu_delta >= idle_delta
                                               ? percent(aggregate_cpu_delta - idle_delta, aggregate_cpu_delta)
                                               : 0.0;
                metrics_.cpu_user_percent = percent(user_delta, aggregate_cpu_delta);
                metrics_.cpu_system_percent = percent(system_delta, aggregate_cpu_delta);
            }
        }

        previous_cpu_ = *cpu;
    }

    auto const& memory = snapshot.performance.memory;
    metrics_.memory_total_bytes = memory.total_bytes;
    metrics_.memory_available_bytes = memory.available_bytes;
    metrics_.memory_cached_bytes = memory.cached_bytes;
    metrics_.memory_used_bytes =
            memory.total_bytes > memory.available_bytes ? memory.total_bytes - memory.available_bytes : 0;
    metrics_.memory_percent = percent(metrics_.memory_used_bytes, memory.total_bytes);

    metrics_.top_cpu_processes.clear();
    metrics_.top_memory_processes.clear();
    metrics_.top_cpu_processes.reserve(snapshot.processes.size());
    metrics_.top_memory_processes.reserve(snapshot.processes.size());
    std::unordered_set<Pid> seen_processes;
    seen_processes.reserve(snapshot.processes.size());

    for (auto const& row : snapshot.processes)
    {
        double cpu_percent = std::max(0.0, row.metrics.cpu_percent);
        if (derive_remote_process_cpu_ && aggregate_cpu_delta > 0)
        {
            auto const previous = previous_processes_.find(row.info.pid);
            if (previous != previous_processes_.end() &&
                previous->second.start_time_ticks == row.info.start_time_ticks &&
                row.info.total_cpu_ticks >= previous->second.cpu_ticks)
            {
                cpu_percent = percent(row.info.total_cpu_ticks - previous->second.cpu_ticks, aggregate_cpu_delta);
            }
        }

        MenuBarProcessMetric metric;
        metric.pid = row.info.pid;
        metric.name = row.info.name.empty() ? row.info.command : row.info.name;
        metric.cpu_percent = cpu_percent;
        metric.memory_bytes = row.metrics.rss_bytes > 0 ? row.metrics.rss_bytes : row.info.rss_bytes;
        metrics_.top_cpu_processes.push_back(metric);
        metrics_.top_memory_processes.push_back(std::move(metric));

        previous_processes_[row.info.pid] = {row.info.total_cpu_ticks, row.info.start_time_ticks};
        seen_processes.insert(row.info.pid);
    }

    for (auto iterator = previous_processes_.begin(); iterator != previous_processes_.end();)
    {
        if (!seen_processes.contains(iterator->first))
        {
            iterator = previous_processes_.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }

    keep_top_processes(metrics_.top_cpu_processes, [](auto const& lhs, auto const& rhs) {
        if (lhs.cpu_percent != rhs.cpu_percent)
        {
            return lhs.cpu_percent > rhs.cpu_percent;
        }
        return lhs.pid < rhs.pid;
    });
    keep_top_processes(metrics_.top_memory_processes, [](auto const& lhs, auto const& rhs) {
        if (lhs.memory_bytes != rhs.memory_bytes)
        {
            return lhs.memory_bytes > rhs.memory_bytes;
        }
        return lhs.pid < rhs.pid;
    });

    auto const elapsed = previous_received_at_
                                 ? std::chrono::duration<double>(received_at - *previous_received_at_)
                                 : std::chrono::duration<double>(0.0);
    metrics_.network_rx_bytes_per_sec = 0.0;
    metrics_.network_tx_bytes_per_sec = 0.0;
    metrics_.network_interfaces.clear();
    metrics_.network_interfaces.reserve(snapshot.performance.networks.size());
    std::unordered_set<std::string> seen_networks;
    seen_networks.reserve(snapshot.performance.networks.size());

    for (auto const& network : snapshot.performance.networks)
    {
        MenuBarNetworkMetric metric;
        metric.name = network.name;
        metric.up = network.up;
        if (auto const previous = previous_networks_.find(network.name); previous != previous_networks_.end())
        {
            metric.rx_bytes_per_sec = rate(network.rx_bytes, previous->second.rx_bytes, elapsed);
            metric.tx_bytes_per_sec = rate(network.tx_bytes, previous->second.tx_bytes, elapsed);
        }

        metrics_.network_rx_bytes_per_sec += metric.rx_bytes_per_sec;
        metrics_.network_tx_bytes_per_sec += metric.tx_bytes_per_sec;
        metrics_.network_interfaces.push_back(std::move(metric));
        previous_networks_[network.name] = {network.rx_bytes, network.tx_bytes};
        seen_networks.insert(network.name);
    }

    for (auto iterator = previous_networks_.begin(); iterator != previous_networks_.end();)
    {
        if (!seen_networks.contains(iterator->first))
        {
            iterator = previous_networks_.erase(iterator);
        }
        else
        {
            ++iterator;
        }
    }

    std::sort(metrics_.network_interfaces.begin(), metrics_.network_interfaces.end(), [](auto const& lhs, auto const& rhs) {
        double const lhs_total = lhs.rx_bytes_per_sec + lhs.tx_bytes_per_sec;
        double const rhs_total = rhs.rx_bytes_per_sec + rhs.tx_bytes_per_sec;
        if (lhs_total != rhs_total)
        {
            return lhs_total > rhs_total;
        }
        return lhs.name < rhs.name;
    });
    if (metrics_.network_interfaces.size() > top_row_count)
    {
        metrics_.network_interfaces.resize(top_row_count);
    }

    metrics_.gpus.clear();
    metrics_.gpu_percent.reset();
    metrics_.gpus.reserve(snapshot.performance.gpus.size());
    for (auto const& gpu : snapshot.performance.gpus)
    {
        metrics_.gpus.push_back(MenuBarGpuMetric{gpu.card,
                                                gpu.vendor,
                                                gpu.device,
                                                gpu.driver,
                                                gpu.usage_percent,
                                                gpu.usage_available,
                                                gpu.vram_used_bytes,
                                                gpu.vram_total_bytes});
        if (gpu.usage_available)
        {
            metrics_.gpu_percent = std::max(metrics_.gpu_percent.value_or(0.0), gpu.usage_percent);
        }
    }

    push_history(metrics_.cpu_history,
                 {received_at, metrics_.cpu_percent, metrics_.cpu_system_percent},
                 received_at);
    push_history(metrics_.memory_history, {received_at, metrics_.memory_percent, 0.0}, received_at);
    if (metrics_.gpu_percent)
    {
        push_history(metrics_.gpu_history, {received_at, *metrics_.gpu_percent, 0.0}, received_at);
    }
    push_history(metrics_.network_history,
                 {received_at, metrics_.network_rx_bytes_per_sec, metrics_.network_tx_bytes_per_sec},
                 received_at);

    previous_received_at_ = received_at;
    return metrics_;
}

MenuBarMetrics const& MenuBarMetricsTracker::metrics() const
{
    return metrics_;
}

} // namespace lt
