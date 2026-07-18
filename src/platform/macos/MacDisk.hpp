#pragma once

#include "model/Types.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lt
{

struct MacDiskProperties
{
    std::string bsd_name;
    std::string model;
    std::string vendor;
    uint64_t size_bytes = 0;
    uint64_t bytes_read = 0;
    uint64_t bytes_written = 0;
    uint64_t read_operations = 0;
    uint64_t write_operations = 0;
    uint64_t read_time_ns = 0;
    uint64_t write_time_ns = 0;
    bool removable = false;
    bool partition = false;
};

[[nodiscard]] std::optional<DiskSample> mac_disk_sample_from_properties(MacDiskProperties const& properties);
void assign_macos_disk_rates(DiskSample& current,
                             DiskSample const& previous,
                             std::chrono::duration<double> elapsed);
void append_macos_mount_disks(std::vector<DiskSample>& disks, std::vector<MountSample> const& mounts);

class MacDiskProvider
{
public:
    [[nodiscard]] std::vector<DiskSample> read_disks() const;
};

} // namespace lt
