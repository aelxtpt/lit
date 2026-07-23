#pragma once

#include "target/TargetBackend.hpp"

#include <chrono>
#include <unordered_map>

namespace lt
{

class LocalMacBackend final : public TargetBackend
{
public:
    [[nodiscard]] TargetIdentity identity() const override;
    [[nodiscard]] TargetCapabilities capabilities() const override;
    [[nodiscard]] SystemSnapshot sample(SampleOptions const& options) override;
    [[nodiscard]] ProcessDetails read_process_details(Pid pid) const override;
    [[nodiscard]] ActionResult run_process_action(TargetProcessActionRequest const& request) const override;
    [[nodiscard]] ServiceDetails
    read_service_details(UnitName const& name, std::string scope = "system", std::size_t journal_lines = 80) const override;
    [[nodiscard]] ActionResult run_service_action(TargetServiceActionRequest const& request) const override;
    [[nodiscard]] ActionResult run_startup_action(TargetStartupActionRequest const& request) const override;
    [[nodiscard]] ActionResult run_disk_action(TargetDiskAction action) const override;

private:
    struct PreviousProcess
    {
        uint64_t cpu_time = 0;
        uint64_t read_bytes = 0;
        uint64_t write_bytes = 0;
    };

    [[nodiscard]] PerformanceSnapshot read_performance() const;
    [[nodiscard]] std::vector<ProcessInfo> list_process_infos() const;
    [[nodiscard]] std::optional<ProcessInfo> read_process_info(Pid pid) const;
    [[nodiscard]] std::vector<ServiceUnit> list_launchd_units() const;
    [[nodiscard]] std::vector<StartupEntry> list_startup_entries() const;
    [[nodiscard]] std::vector<SocketInfo> list_connections(std::vector<ProcessInfo> const& processes) const;
    [[nodiscard]] std::vector<FileDescriptorInfo> read_fds(Pid pid) const;
    [[nodiscard]] std::vector<SocketInfo> read_process_sockets(ProcessInfo const& process) const;
    [[nodiscard]] ActionResult send_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult send_tree_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult send_group_signal(Pid pid, int signal, char const* name) const;
    [[nodiscard]] ActionResult set_priority(Pid pid, int nice) const;

    void assign_cpu_usage(PerformanceSnapshot& performance);
    void assign_disk_rates(PerformanceSnapshot& performance, std::chrono::steady_clock::time_point now);
    void assign_process_metrics(std::vector<ProcessRow>& rows,
                                std::chrono::steady_clock::time_point now,
                                uint64_t total_memory);

    std::unordered_map<std::string, CpuCoreSample> previous_cpus_;
    std::unordered_map<std::string, DiskSample> previous_disks_;
    mutable std::size_t proc_pidinfo_failures_ = 0;
    std::unordered_map<Pid, PreviousProcess> previous_processes_;
    std::chrono::steady_clock::time_point previous_at_{};
};

} // namespace lt
