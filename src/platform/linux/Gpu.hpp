#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <vector>

namespace lt
{

class GpuProvider
{
public:
    explicit GpuProvider(std::filesystem::path drm_root = "/sys/class/drm");
    [[nodiscard]] std::vector<GpuSample> read_gpus() const;

private:
    std::filesystem::path drm_root_;
};

} // namespace lt
