#include "platform/linux/LinuxSampler.hpp"

#include "core/Severity.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace lt
{

namespace
{

uint64_t cpu_total(CpuCoreSample const& cpu)
{
    return cpu.user + cpu.nice + cpu.system + cpu.idle + cpu.iowait + cpu.irq + cpu.softirq + cpu.steal;
}

uint64_t cpu_idle(CpuCoreSample const& cpu)
{
    return cpu.idle + cpu.iowait;
}

uint64_t rate_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0;
    }
    return static_cast<uint64_t>(std::llround(static_cast<double>(current - previous) / elapsed.count()));
}

uint64_t sector_bytes_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0;
    }
    return static_cast<uint64_t>(std::llround((static_cast<double>(current - previous) * 512.0) / elapsed.count()));
}

} // namespace

LinuxSampler::LinuxSampler()
{
    (void)bpf_.load();
}

SystemSnapshot LinuxSampler::sample()
{
    auto const now = std::chrono::steady_clock::now();
    SystemSnapshot snapshot;
    snapshot.at = now;
    snapshot.bpf = bpf_.runtime_status();
    snapshot.process_events = bpf_.drain_events();
    snapshot.performance = sysfs_.read_performance();
    assign_cpu_usage(snapshot.performance);
    assign_disk_rates(snapshot.performance, now);
    snapshot.processes = sample_processes(snapshot.performance, now);

    if (collect_services_)
    {
        snapshot.services = systemd_.list_units();
    }
    if (collect_startup_)
    {
        snapshot.startup_entries = startup_.list_entries();
    }
    if (collect_connections_)
    {
        snapshot.connections = network_.list_connections();
        std::unordered_map<Pid, ProcessMetrics> metrics_by_pid;
        metrics_by_pid.reserve(snapshot.processes.size());
        for (auto const& row : snapshot.processes)
        {
            metrics_by_pid.emplace(row.info.pid, row.metrics);
        }
        for (auto& socket : snapshot.connections)
        {
            if (!socket.pid)
            {
                continue;
            }
            if (auto const it = metrics_by_pid.find(*socket.pid); it != metrics_by_pid.end())
            {
                socket.rx_bytes_per_sec = it->second.rx_bytes_per_sec;
                socket.tx_bytes_per_sec = it->second.tx_bytes_per_sec;
            }
        }
    }

    previous_at_ = now;
    return snapshot;
}

std::vector<ProcessRow> LinuxSampler::sample_processes(PerformanceSnapshot const& performance,
                                                       std::chrono::steady_clock::time_point now)
{
    auto const processes = procfs_.list_processes();
    auto const total_cpu = procfs_.read_total_cpu_ticks();
    auto const cpu_delta = previous_total_cpu_ticks_ == 0 || total_cpu < previous_total_cpu_ticks_
                                   ? 0
                                   : total_cpu - previous_total_cpu_ticks_;
    auto const elapsed = previous_at_.time_since_epoch().count() == 0
                                 ? std::chrono::duration<double>(0.0)
                                 : std::chrono::duration<double>(now - previous_at_);

    std::vector<ProcessRow> rows;
    rows.reserve(processes.size());
    std::unordered_set<Pid> seen;

    for (auto const& process : processes)
    {
        ProcessRow row;
        row.info = process;
        row.metrics.rss_bytes = process.rss_bytes;
        row.metrics.vms_bytes = process.vms_bytes;

        if (auto const prev = previous_processes_.find(process.pid); prev != previous_processes_.end())
        {
            if (cpu_delta > 0 && process.total_cpu_ticks >= prev->second.cpu_ticks)
            {
                row.metrics.cpu_percent = (static_cast<double>(process.total_cpu_ticks - prev->second.cpu_ticks) /
                                           static_cast<double>(cpu_delta)) *
                                          100.0;
            }
            row.metrics.read_bytes_per_sec = rate_per_second(process.read_bytes, prev->second.read_bytes, elapsed);
            row.metrics.write_bytes_per_sec = rate_per_second(process.write_bytes, prev->second.write_bytes, elapsed);
        }

        if (auto const bpf_io = bpf_.read_process_io(process.pid))
        {
            if (bpf_io->has_network)
            {
                row.metrics.rx_bytes_per_sec = bpf_io->rx_bytes_per_sec;
                row.metrics.tx_bytes_per_sec = bpf_io->tx_bytes_per_sec;
            }
            if (bpf_io->has_disk)
            {
                row.metrics.read_bytes_per_sec = bpf_io->disk_read_bytes_per_sec;
                row.metrics.write_bytes_per_sec = bpf_io->disk_write_bytes_per_sec;
            }
        }

        previous_processes_[process.pid] =
                PreviousProcess{process.total_cpu_ticks, process.read_bytes, process.write_bytes};
        seen.insert(process.pid);
        rows.push_back(std::move(row));
    }

    for (auto it = previous_processes_.begin(); it != previous_processes_.end();)
    {
        if (!seen.contains(it->first))
        {
            it = previous_processes_.erase(it);
        }
        else
        {
            ++it;
        }
    }
    previous_total_cpu_ticks_ = total_cpu;

    assign_severity_scores(rows, performance.memory.total_bytes);
    std::sort(rows.begin(), rows.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.metrics.severity_score != rhs.metrics.severity_score)
        {
            return lhs.metrics.severity_score > rhs.metrics.severity_score;
        }
        return lhs.info.pid < rhs.info.pid;
    });
    return rows;
}

void LinuxSampler::assign_cpu_usage(PerformanceSnapshot& performance)
{
    for (auto& cpu : performance.cpus)
    {
        if (auto const previous = previous_cpus_.find(cpu.id); previous != previous_cpus_.end())
        {
            auto const total_now = cpu_total(cpu);
            auto const total_prev = cpu_total(previous->second);
            auto const idle_now = cpu_idle(cpu);
            auto const idle_prev = cpu_idle(previous->second);
            if (total_now >= total_prev && idle_now >= idle_prev)
            {
                auto const total_delta = total_now - total_prev;
                auto const idle_delta = idle_now - idle_prev;
                if (total_delta > 0)
                {
                    cpu.usage_percent =
                            (static_cast<double>(total_delta - idle_delta) / static_cast<double>(total_delta)) * 100.0;
                }
            }
        }
        previous_cpus_[cpu.id] = cpu;
    }
}

void LinuxSampler::assign_disk_rates(PerformanceSnapshot& performance, std::chrono::steady_clock::time_point now)
{
    auto const elapsed = previous_at_.time_since_epoch().count() == 0
                                 ? std::chrono::duration<double>(0.0)
                                 : std::chrono::duration<double>(now - previous_at_);
    double const elapsed_ms = elapsed.count() * 1000.0;
    std::unordered_set<std::string> seen;
    seen.reserve(performance.disks.size());

    for (auto& disk : performance.disks)
    {
        if (auto const previous = previous_disks_.find(disk.name); previous != previous_disks_.end())
        {
            auto const& prev = previous->second;
            disk.read_bytes_per_sec = sector_bytes_per_second(disk.sectors_read, prev.sectors_read, elapsed);
            disk.write_bytes_per_sec = sector_bytes_per_second(disk.sectors_written, prev.sectors_written, elapsed);
            if (elapsed.count() > 0.0)
            {
                if (disk.reads_completed >= prev.reads_completed)
                {
                    disk.read_iops = static_cast<double>(disk.reads_completed - prev.reads_completed) / elapsed.count();
                }
                if (disk.writes_completed >= prev.writes_completed)
                {
                    disk.write_iops =
                            static_cast<double>(disk.writes_completed - prev.writes_completed) / elapsed.count();
                }
            }
            if (elapsed_ms > 0.0)
            {
                if (disk.io_ms >= prev.io_ms)
                {
                    disk.utilization_percent =
                            std::clamp((static_cast<double>(disk.io_ms - prev.io_ms) / elapsed_ms) * 100.0, 0.0, 100.0);
                }
                if (disk.weighted_io_ms >= prev.weighted_io_ms)
                {
                    disk.avg_queue_depth = static_cast<double>(disk.weighted_io_ms - prev.weighted_io_ms) / elapsed_ms;
                }
            }
            if (disk.reads_completed >= prev.reads_completed && disk.read_ms >= prev.read_ms)
            {
                auto const reads_delta = disk.reads_completed - prev.reads_completed;
                if (reads_delta > 0)
                {
                    disk.avg_read_latency_ms =
                            static_cast<double>(disk.read_ms - prev.read_ms) / static_cast<double>(reads_delta);
                }
            }
            if (disk.writes_completed >= prev.writes_completed && disk.write_ms >= prev.write_ms)
            {
                auto const writes_delta = disk.writes_completed - prev.writes_completed;
                if (writes_delta > 0)
                {
                    disk.avg_write_latency_ms =
                            static_cast<double>(disk.write_ms - prev.write_ms) / static_cast<double>(writes_delta);
                }
            }
        }

        previous_disks_[disk.name] = PreviousDisk{disk.sectors_read,
                                                  disk.sectors_written,
                                                  disk.reads_completed,
                                                  disk.writes_completed,
                                                  disk.read_ms,
                                                  disk.write_ms,
                                                  disk.io_ms,
                                                  disk.weighted_io_ms};
        seen.insert(disk.name);
    }

    for (auto it = previous_disks_.begin(); it != previous_disks_.end();)
    {
        if (!seen.contains(it->first))
        {
            it = previous_disks_.erase(it);
        }
        else
        {
            ++it;
        }
    }
}

} // namespace lt
