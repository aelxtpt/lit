#pragma once

#include "model/Types.hpp"

#include <filesystem>

namespace lt
{

class SysfsProvider
{
public:
    SysfsProvider(std::filesystem::path proc_root = "/proc", std::filesystem::path sys_root = "/sys");

    [[nodiscard]] PerformanceSnapshot read_performance() const;

private:
    [[nodiscard]] std::vector<CpuCoreSample> read_cpus() const;
    [[nodiscard]] MemorySample read_memory() const;
    [[nodiscard]] std::vector<DiskSample> read_disks() const;
    [[nodiscard]] std::vector<MountSample> read_mounts() const;
    [[nodiscard]] std::vector<NetworkInterfaceSample> read_networks() const;
    [[nodiscard]] std::chrono::seconds read_uptime() const;
    [[nodiscard]] std::string read_kernel_release() const;
    [[nodiscard]] std::string read_distro() const;

    std::filesystem::path proc_root_;
    std::filesystem::path sys_root_;
};

} // namespace lt
