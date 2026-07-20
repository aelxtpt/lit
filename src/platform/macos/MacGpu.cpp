#include "platform/macos/MacGpu.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <sstream>
#include <utility>

namespace lt
{
namespace
{

class CfObject
{
public:
    explicit CfObject(CFTypeRef value = nullptr) : value_(value) {}

    CfObject(CfObject const&) = delete;
    CfObject& operator=(CfObject const&) = delete;

    CfObject(CfObject&& other) noexcept : value_(std::exchange(other.value_, nullptr)) {}

    CfObject& operator=(CfObject&& other) noexcept
    {
        if (this != &other)
        {
            reset(std::exchange(other.value_, nullptr));
        }
        return *this;
    }

    ~CfObject()
    {
        reset();
    }

    [[nodiscard]] CFTypeRef get() const
    {
        return value_;
    }

    void reset(CFTypeRef value = nullptr)
    {
        if (value_ != nullptr)
        {
            CFRelease(value_);
        }
        value_ = value;
    }

private:
    CFTypeRef value_ = nullptr;
};

class IoIterator
{
public:
    explicit IoIterator(io_iterator_t iterator = IO_OBJECT_NULL) : iterator_(iterator) {}

    IoIterator(IoIterator const&) = delete;
    IoIterator& operator=(IoIterator const&) = delete;

    ~IoIterator()
    {
        if (iterator_ != IO_OBJECT_NULL)
        {
            IOObjectRelease(iterator_);
        }
    }

    [[nodiscard]] io_object_t next() const
    {
        return IOIteratorNext(iterator_);
    }

private:
    io_iterator_t iterator_ = IO_OBJECT_NULL;
};

class IoObject
{
public:
    explicit IoObject(io_object_t object = IO_OBJECT_NULL) : object_(object) {}

    IoObject(IoObject const&) = delete;
    IoObject& operator=(IoObject const&) = delete;

    ~IoObject()
    {
        if (object_ != IO_OBJECT_NULL)
        {
            IOObjectRelease(object_);
        }
    }

    [[nodiscard]] io_object_t get() const
    {
        return object_;
    }

private:
    io_object_t object_ = IO_OBJECT_NULL;
};

std::string cf_string_value(CFTypeRef value)
{
    if (value == nullptr)
    {
        return {};
    }

    if (CFGetTypeID(value) == CFStringGetTypeID())
    {
        char buffer[512] = {};
        if (CFStringGetCString(static_cast<CFStringRef>(value), buffer, sizeof(buffer), kCFStringEncodingUTF8))
        {
            return buffer;
        }
    }

    if (CFGetTypeID(value) == CFDataGetTypeID())
    {
        auto const data = static_cast<CFDataRef>(value);
        auto const length = CFDataGetLength(data);
        auto const* bytes = CFDataGetBytePtr(data);
        if (bytes != nullptr && length > 0)
        {
            std::string text{reinterpret_cast<char const*>(bytes), reinterpret_cast<char const*>(bytes + length)};
            if (auto const nul = text.find('\0'); nul != std::string::npos)
            {
                text.resize(nul);
            }
            return text;
        }
    }

    return {};
}

std::optional<uint64_t> cf_u64_value(CFTypeRef value)
{
    if (value == nullptr)
    {
        return std::nullopt;
    }

    if (CFGetTypeID(value) == CFNumberGetTypeID())
    {
        int64_t number = 0;
        if (CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &number) && number >= 0)
        {
            return static_cast<uint64_t>(number);
        }
    }

    if (CFGetTypeID(value) == CFDataGetTypeID())
    {
        auto const data = static_cast<CFDataRef>(value);
        auto const length = std::min<CFIndex>(CFDataGetLength(data), 8);
        auto const* bytes = CFDataGetBytePtr(data);
        if (bytes == nullptr || length <= 0)
        {
            return std::nullopt;
        }

        uint64_t number = 0;
        std::memcpy(&number, bytes, static_cast<std::size_t>(length));
        return number;
    }

    return std::nullopt;
}

std::optional<double> cf_double_value(CFTypeRef value)
{
    if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID())
    {
        return std::nullopt;
    }

    double number = 0.0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberDoubleType, &number))
    {
        return std::nullopt;
    }

    return std::isfinite(number) ? std::optional<double>(number) : std::nullopt;
}

CfObject copy_property(io_registry_entry_t entry, CFStringRef key)
{
    return CfObject(IORegistryEntryCreateCFProperty(entry, key, kCFAllocatorDefault, 0));
}

std::string string_property(io_registry_entry_t entry, CFStringRef key)
{
    auto value = copy_property(entry, key);
    return cf_string_value(value.get());
}

uint32_t vendor_id_property(io_registry_entry_t entry)
{
    auto value = copy_property(entry, CFSTR("vendor-id"));
    return static_cast<uint32_t>(cf_u64_value(value.get()).value_or(0));
}

std::optional<MacGpuDeviceProperties> properties_from_service(io_registry_entry_t service)
{
    MacGpuDeviceProperties properties;
    properties.model = string_property(service, CFSTR("model"));
    properties.io_class = string_property(service, CFSTR("IOClass"));
    properties.driver = string_property(service, CFSTR("CFBundleIdentifierKernel"));
    if (properties.driver.empty())
    {
        properties.driver = string_property(service, CFSTR("CFBundleIdentifier"));
    }
    properties.vendor_id = vendor_id_property(service);

    auto stats = copy_property(service, CFSTR("PerformanceStatistics"));
    if (stats.get() != nullptr && CFGetTypeID(stats.get()) == CFDictionaryGetTypeID())
    {
        auto const dict = static_cast<CFDictionaryRef>(stats.get());
        if (auto const usage = cf_double_value(CFDictionaryGetValue(dict, CFSTR("Device Utilization %"))))
        {
            properties.usage_percent = *usage;
            properties.usage_available = true;
        }
        properties.memory_used_bytes =
                cf_u64_value(CFDictionaryGetValue(dict, CFSTR("In use system memory"))).value_or(0);
        properties.memory_total_bytes =
                cf_u64_value(CFDictionaryGetValue(dict, CFSTR("Alloc system memory"))).value_or(0);
    }

    if (properties.model.empty() && properties.io_class.empty())
    {
        return std::nullopt;
    }

    return properties;
}

} // namespace

std::string mac_gpu_vendor_name(uint32_t vendor_id)
{
    switch (vendor_id)
    {
        case 0x106b:
            return "Apple";
        case 0x10de:
            return "NVIDIA";
        case 0x1002:
        case 0x1022:
            return "AMD";
        case 0x8086:
            return "Intel";
        default:
            break;
    }

    if (vendor_id == 0)
    {
        return "unknown";
    }

    std::ostringstream out;
    out << "0x" << std::hex << vendor_id;
    return out.str();
}

GpuSample mac_gpu_sample_from_properties(MacGpuDeviceProperties const& properties, std::size_t index)
{
    GpuSample gpu;
    gpu.card = "gpu" + std::to_string(index);
    gpu.vendor = mac_gpu_vendor_name(properties.vendor_id);
    gpu.device = properties.model.empty() ? properties.io_class : properties.model;
    gpu.driver = properties.driver;
    gpu.usage_percent = std::clamp(properties.usage_percent, 0.0, 100.0);
    gpu.usage_available = properties.usage_available;
    gpu.vram_used_bytes = properties.memory_used_bytes;
    gpu.vram_total_bytes = properties.memory_total_bytes;
    return gpu;
}

std::vector<GpuSample> MacGpuProvider::read_gpus() const
{
    CFMutableDictionaryRef matching = IOServiceMatching("IOAccelerator");
    if (matching == nullptr)
    {
        return {};
    }

    io_iterator_t raw_iterator = IO_OBJECT_NULL;
    // IOServiceGetMatchingServices consumes the matching dictionary reference.
    if (IOServiceGetMatchingServices(kIOMainPortDefault, matching, &raw_iterator) != KERN_SUCCESS)
    {
        return {};
    }

    std::vector<GpuSample> gpus;
    IoIterator iterator(raw_iterator);
    while (true)
    {
        IoObject service(iterator.next());
        if (service.get() == IO_OBJECT_NULL)
        {
            break;
        }

        auto properties = properties_from_service(service.get());
        if (!properties)
        {
            continue;
        }

        gpus.push_back(mac_gpu_sample_from_properties(*properties, gpus.size()));
    }

    return gpus;
}

} // namespace lt
