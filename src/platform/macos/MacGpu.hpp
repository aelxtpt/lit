#pragma once

#include "model/Types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lt
{

struct MacGpuDeviceProperties
{
    std::string model;
    std::string io_class;
    std::string driver;
    uint32_t vendor_id = 0;
    double usage_percent = 0.0;
    bool usage_available = false;
    uint64_t memory_used_bytes = 0;
    uint64_t memory_total_bytes = 0;
};

[[nodiscard]] std::string mac_gpu_vendor_name(uint32_t vendor_id);
[[nodiscard]] GpuSample mac_gpu_sample_from_properties(MacGpuDeviceProperties const& properties, std::size_t index);

class MacGpuProvider
{
public:
    [[nodiscard]] std::vector<GpuSample> read_gpus() const;
};

} // namespace lt
