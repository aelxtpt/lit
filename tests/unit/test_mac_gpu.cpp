#include "Test.hpp"
#include "platform/macos/MacGpu.hpp"

namespace lt::test
{
namespace
{

void maps_known_gpu_vendors()
{
    require(mac_gpu_vendor_name(0x106b) == "Apple", "Apple vendor mapping mismatch");
    require(mac_gpu_vendor_name(0x8086) == "Intel", "Intel vendor mapping mismatch");
    require(mac_gpu_vendor_name(0x10de) == "NVIDIA", "NVIDIA vendor mapping mismatch");
    require(mac_gpu_vendor_name(0x1002) == "AMD", "AMD vendor mapping mismatch");
    require(mac_gpu_vendor_name(0x1234) == "0x1234", "unknown vendor mapping mismatch");
    require(mac_gpu_vendor_name(0) == "unknown", "missing vendor mapping mismatch");
}

void builds_gpu_samples_from_iokit_properties()
{
    MacGpuDeviceProperties properties;
    properties.model = "Apple M4";
    properties.io_class = "AGXAcceleratorG16G";
    properties.driver = "com.apple.AGXG16G";
    properties.vendor_id = 0x106b;
    properties.usage_percent = 125.0;
    properties.usage_available = true;
    properties.memory_used_bytes = 64;
    properties.memory_total_bytes = 128;

    auto const sample = mac_gpu_sample_from_properties(properties, 2);
    require(sample.card == "gpu2", "GPU card label mismatch");
    require(sample.vendor == "Apple", "GPU vendor mismatch");
    require(sample.device == "Apple M4", "GPU device mismatch");
    require(sample.driver == "com.apple.AGXG16G", "GPU driver mismatch");
    require(sample.usage_percent == 100.0, "GPU usage should be clamped");
    require(sample.usage_available, "GPU usage availability mismatch");
    require(sample.vram_used_bytes == 64, "GPU memory used mismatch");
    require(sample.vram_total_bytes == 128, "GPU memory total mismatch");
}

void falls_back_to_iokit_class_for_device_name()
{
    MacGpuDeviceProperties properties;
    properties.io_class = "IOAccelerator";
    properties.usage_percent = -25.0;

    auto const sample = mac_gpu_sample_from_properties(properties, 0);
    require(sample.device == "IOAccelerator", "GPU device fallback mismatch");
    require(sample.usage_percent == 0.0, "negative GPU usage should be clamped");
    require(!sample.usage_available, "missing GPU usage should remain unavailable");
}

} // namespace

void mac_gpu_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac gpu maps known vendors", maps_known_gpu_vendors});
    cases.push_back({"mac gpu builds samples from iokit properties", builds_gpu_samples_from_iokit_properties});
    cases.push_back({"mac gpu falls back to iokit class name", falls_back_to_iokit_class_for_device_name});
}

} // namespace lt::test
