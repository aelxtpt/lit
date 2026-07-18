#pragma once

#include "model/Snapshot.hpp"
#include "platform/linux/BpfManager.hpp"
#include "platform/linux/Netlink.hpp"
#include "platform/linux/Procfs.hpp"
#include "platform/linux/Startup.hpp"
#include "platform/linux/Sysfs.hpp"
#include "platform/linux/Systemd.hpp"

#include <chrono>
#include <unordered_map>

namespace lt
{

class LinuxSampler
{
public:
    LinuxSampler();

    [[nodiscard]] SystemSnapshot sample();

    void set_collect_services(bool value) { collect_services_ = value; }

    void set_collect_startup(bool value) { collect_startup_ = value; }

    void set_collect_connections(bool value) { collect_connections_ = value; }

private:
    struct PreviousProcess
    {
        uint64_t cpu_ticks = 0;
        uint64_t read_bytes = 0;
        uint64_t write_bytes = 0;
    };

    struct PreviousDisk
    {
        uint64_t sectors_read = 0;
        uint64_t sectors_written = 0;
        uint64_t reads_completed = 0;
        uint64_t writes_completed = 0;
        uint64_t read_ms = 0;
        uint64_t write_ms = 0;
        uint64_t io_ms = 0;
        uint64_t weighted_io_ms = 0;
    };

    [[nodiscard]] std::vector<ProcessRow> sample_processes(PerformanceSnapshot const& performance,
                                                           std::chrono::steady_clock::time_point now);
    void assign_cpu_usage(PerformanceSnapshot& performance);
    void assign_disk_rates(PerformanceSnapshot& performance, std::chrono::steady_clock::time_point now);

    ProcfsProvider procfs_;
    SysfsProvider sysfs_;
    SystemdProvider systemd_;
    StartupProvider startup_;
    NetworkProvider network_;
    BpfManager bpf_;

    std::unordered_map<Pid, PreviousProcess> previous_processes_;
    uint64_t previous_total_cpu_ticks_ = 0;
    std::unordered_map<std::string, CpuCoreSample> previous_cpus_;
    std::unordered_map<std::string, PreviousDisk> previous_disks_;
    std::chrono::steady_clock::time_point previous_at_{};
    bool collect_services_ = true;
    bool collect_startup_ = true;
    bool collect_connections_ = true;
};

} // namespace lt
