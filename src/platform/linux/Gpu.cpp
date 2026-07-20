#include "platform/linux/Gpu.hpp"

#include "platform/linux/LinuxHelpers.hpp"

#include <algorithm>
#include <filesystem>
#include <optional>

namespace lt
{

namespace
{

std::string vendor_name(std::string const& vendor_id)
{
    if (vendor_id == "0x10de")
    {
        return "NVIDIA";
    }
    if (vendor_id == "0x1002" || vendor_id == "0x1022")
    {
        return "AMD";
    }
    if (vendor_id == "0x8086")
    {
        return "Intel";
    }
    return vendor_id.empty() ? "unknown" : vendor_id;
}

uint64_t read_u64_file(std::filesystem::path const& path)
{
    auto const text = linux_helpers::trim(linux_helpers::read_text_file(path).value_or("0"));
    return linux_helpers::parse_u64(text).value_or(0);
}

std::optional<double> read_percent_file(std::filesystem::path const& path)
{
    auto const text = linux_helpers::read_text_file(path);
    if (!text)
    {
        return std::nullopt;
    }

    auto const value = linux_helpers::parse_u64(linux_helpers::trim(*text));
    if (!value)
    {
        return std::nullopt;
    }

    return std::clamp(static_cast<double>(*value), 0.0, 100.0);
}

} // namespace

GpuProvider::GpuProvider(std::filesystem::path drm_root) : drm_root_(std::move(drm_root)) {}

std::vector<GpuSample> GpuProvider::read_gpus() const
{
    std::vector<GpuSample> gpus;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(drm_root_, ec))
    {
        auto const card = entry.path().filename().string();
        if (!entry.is_directory() || !card.starts_with("card") || card.find('-') != std::string::npos)
        {
            continue;
        }
        auto const device_path = entry.path() / "device";
        auto const vendor_id = linux_helpers::trim(linux_helpers::read_text_file(device_path / "vendor").value_or(""));
        auto const device_id = linux_helpers::trim(linux_helpers::read_text_file(device_path / "device").value_or(""));
        auto const driver = linux_helpers::read_symlink_string(device_path / "driver");

        GpuSample gpu;
        gpu.card = card;
        gpu.vendor = vendor_name(vendor_id);
        gpu.device = device_id;
        gpu.driver = std::filesystem::path(driver).filename().string();
        if (auto const usage = read_percent_file(device_path / "gpu_busy_percent"))
        {
            gpu.usage_percent = *usage;
            gpu.usage_available = true;
        }
        gpu.vram_used_bytes = read_u64_file(device_path / "mem_info_vram_used");
        gpu.vram_total_bytes = read_u64_file(device_path / "mem_info_vram_total");
        gpus.push_back(std::move(gpu));
    }
    return gpus;
}

} // namespace lt
