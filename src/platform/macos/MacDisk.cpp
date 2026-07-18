#include "platform/macos/MacDisk.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/storage/IOBlockStorageDriver.h>

#include <algorithm>
#include <cstring>
#include <cmath>
#include <optional>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace lt
{
namespace
{

constexpr uint64_t disk_sector_size = 512;
constexpr uint64_t ns_per_ms = 1'000'000;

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

class IoObject
{
public:
    explicit IoObject(io_object_t value = IO_OBJECT_NULL) : value_(value) {}

    IoObject(IoObject const&) = delete;
    IoObject& operator=(IoObject const&) = delete;

    IoObject(IoObject&& other) noexcept : value_(std::exchange(other.value_, IO_OBJECT_NULL)) {}

    IoObject& operator=(IoObject&& other) noexcept
    {
        if (this != &other)
        {
            reset(std::exchange(other.value_, IO_OBJECT_NULL));
        }
        return *this;
    }

    ~IoObject()
    {
        reset();
    }

    [[nodiscard]] io_object_t get() const
    {
        return value_;
    }

    void reset(io_object_t value = IO_OBJECT_NULL)
    {
        if (value_ != IO_OBJECT_NULL)
        {
            IOObjectRelease(value_);
        }
        value_ = value;
    }

private:
    io_object_t value_ = IO_OBJECT_NULL;
};

std::string cf_string_value(CFTypeRef value)
{
    if (value == nullptr || CFGetTypeID(value) != CFStringGetTypeID())
    {
        return {};
    }

    char buffer[512] = {};
    if (!CFStringGetCString(static_cast<CFStringRef>(value), buffer, sizeof(buffer), kCFStringEncodingUTF8))
    {
        return {};
    }

    return buffer;
}

uint64_t cf_u64_value(CFTypeRef value)
{
    if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID())
    {
        return 0;
    }

    int64_t number = 0;
    if (!CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt64Type, &number) || number < 0)
    {
        return 0;
    }

    return static_cast<uint64_t>(number);
}

bool cf_bool_value(CFTypeRef value)
{
    if (value == nullptr || CFGetTypeID(value) != CFBooleanGetTypeID())
    {
        return false;
    }

    return CFBooleanGetValue(static_cast<CFBooleanRef>(value));
}

std::string registry_name(io_registry_entry_t entry)
{
    io_name_t name{};
    if (IORegistryEntryGetName(entry, name) != KERN_SUCCESS)
    {
        return {};
    }

    return name;
}

CfObject registry_properties(io_registry_entry_t entry)
{
    CFMutableDictionaryRef properties = nullptr;
    if (IORegistryEntryCreateCFProperties(entry, &properties, kCFAllocatorDefault, 0) != KERN_SUCCESS)
    {
        return CfObject();
    }

    return CfObject(properties);
}

std::optional<MacDiskProperties> media_properties(io_registry_entry_t media)
{
    auto properties = registry_properties(media);
    if (properties.get() == nullptr || CFGetTypeID(properties.get()) != CFDictionaryGetTypeID())
    {
        return std::nullopt;
    }

    auto const dictionary = static_cast<CFDictionaryRef>(properties.get());
    MacDiskProperties disk;
    disk.bsd_name = cf_string_value(CFDictionaryGetValue(dictionary, CFSTR("BSD Name")));
    disk.model = registry_name(media);
    disk.size_bytes = cf_u64_value(CFDictionaryGetValue(dictionary, CFSTR("Size")));
    disk.removable = cf_bool_value(CFDictionaryGetValue(dictionary, CFSTR("Removable")));
    disk.partition = !cf_bool_value(CFDictionaryGetValue(dictionary, CFSTR("Whole")));
    if (disk.bsd_name.empty())
    {
        return std::nullopt;
    }

    return disk;
}

void apply_driver_statistics(CFDictionaryRef statistics, MacDiskProperties& disk)
{
    disk.bytes_read =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsBytesReadKey)));
    disk.bytes_written =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsBytesWrittenKey)));
    disk.read_operations =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsReadsKey)));
    disk.write_operations =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsWritesKey)));
    disk.read_time_ns =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsTotalReadTimeKey)));
    disk.write_time_ns =
            cf_u64_value(CFDictionaryGetValue(statistics, CFSTR(kIOBlockStorageDriverStatisticsTotalWriteTimeKey)));
}

std::optional<MacDiskProperties> disk_properties_from_driver(io_registry_entry_t driver)
{
    auto driver_properties = registry_properties(driver);
    if (driver_properties.get() == nullptr || CFGetTypeID(driver_properties.get()) != CFDictionaryGetTypeID())
    {
        return std::nullopt;
    }

    auto const driver_dictionary = static_cast<CFDictionaryRef>(driver_properties.get());
    auto const statistics_value = CFDictionaryGetValue(driver_dictionary, CFSTR(kIOBlockStorageDriverStatisticsKey));
    if (statistics_value == nullptr || CFGetTypeID(statistics_value) != CFDictionaryGetTypeID())
    {
        return std::nullopt;
    }

    auto const statistics = static_cast<CFDictionaryRef>(statistics_value);
    io_iterator_t raw_children = IO_OBJECT_NULL;
    if (IORegistryEntryGetChildIterator(driver, kIOServicePlane, &raw_children) != KERN_SUCCESS)
    {
        return std::nullopt;
    }

    IoObject children(raw_children);
    while (auto child = IOIteratorNext(children.get()))
    {
        IoObject child_ref(child);
        auto disk = media_properties(child_ref.get());
        if (!disk)
        {
            continue;
        }

        apply_driver_statistics(statistics, *disk);
        return disk;
    }

    return std::nullopt;
}

std::string disk_key(std::string value)
{
    constexpr std::string_view dev_prefix = "/dev/";
    if (value.starts_with(dev_prefix))
    {
        value.erase(0, dev_prefix.size());
    }

    return value;
}

bool is_device_mount(std::string_view source)
{
    return source.starts_with("/dev/");
}

uint64_t sector_bytes_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0;
    }

    auto const bytes = static_cast<double>(current - previous) * static_cast<double>(disk_sector_size);
    return static_cast<uint64_t>(std::llround(bytes / elapsed.count()));
}

double operations_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0.0;
    }

    return static_cast<double>(current - previous) / elapsed.count();
}

double average_latency_ms(uint64_t current_ops, uint64_t previous_ops, uint64_t current_ms, uint64_t previous_ms)
{
    if (current_ops < previous_ops || current_ms < previous_ms)
    {
        return 0.0;
    }

    auto const ops_delta = current_ops - previous_ops;
    if (ops_delta == 0)
    {
        return 0.0;
    }

    return static_cast<double>(current_ms - previous_ms) / static_cast<double>(ops_delta);
}

double busy_percent(DiskSample const& current, DiskSample const& previous, std::chrono::duration<double> elapsed)
{
    if (elapsed.count() <= 0.0 || current.read_ms < previous.read_ms || current.write_ms < previous.write_ms)
    {
        return 0.0;
    }

    auto const elapsed_ms = elapsed.count() * 1000.0;
    auto const busy_ms =
            static_cast<double>((current.read_ms - previous.read_ms) + (current.write_ms - previous.write_ms));
    return std::clamp((busy_ms / elapsed_ms) * 100.0, 0.0, 100.0);
}

} // namespace

std::optional<DiskSample> mac_disk_sample_from_properties(MacDiskProperties const& properties)
{
    if (properties.bsd_name.empty())
    {
        return std::nullopt;
    }

    DiskSample disk;
    disk.name = properties.bsd_name;
    disk.size_bytes = properties.size_bytes;
    disk.reads_completed = properties.read_operations;
    disk.writes_completed = properties.write_operations;
    disk.sectors_read = properties.bytes_read / disk_sector_size;
    disk.sectors_written = properties.bytes_written / disk_sector_size;
    disk.read_ms = properties.read_time_ns / ns_per_ms;
    disk.write_ms = properties.write_time_ns / ns_per_ms;
    disk.removable = properties.removable;
    disk.partition = properties.partition;
    disk.model = properties.model;
    disk.vendor = properties.vendor;
    return disk;
}

void assign_macos_disk_rates(DiskSample& current,
                             DiskSample const& previous,
                             std::chrono::duration<double> elapsed)
{
    current.read_bytes_per_sec = sector_bytes_per_second(current.sectors_read, previous.sectors_read, elapsed);
    current.write_bytes_per_sec = sector_bytes_per_second(current.sectors_written, previous.sectors_written, elapsed);
    current.read_iops = operations_per_second(current.reads_completed, previous.reads_completed, elapsed);
    current.write_iops = operations_per_second(current.writes_completed, previous.writes_completed, elapsed);
    current.utilization_percent = busy_percent(current, previous, elapsed);
    current.avg_read_latency_ms = average_latency_ms(
            current.reads_completed, previous.reads_completed, current.read_ms, previous.read_ms);
    current.avg_write_latency_ms = average_latency_ms(
            current.writes_completed, previous.writes_completed, current.write_ms, previous.write_ms);
}

void append_macos_mount_disks(std::vector<DiskSample>& disks, std::vector<MountSample> const& mounts)
{
    std::unordered_set<std::string> seen;
    seen.reserve(disks.size() + mounts.size());
    for (auto const& disk : disks)
    {
        seen.insert(disk_key(disk.name));
    }

    for (auto const& mount : mounts)
    {
        if (!is_device_mount(mount.source))
        {
            continue;
        }

        auto const key = disk_key(mount.source);
        if (key.empty() || seen.contains(key))
        {
            continue;
        }

        seen.insert(key);
        DiskSample disk;
        disk.name = mount.source;
        disk.size_bytes = mount.total_bytes;
        disk.partition = true;
        disks.push_back(std::move(disk));
    }
}

std::vector<DiskSample> MacDiskProvider::read_disks() const
{
    std::vector<DiskSample> disks;
    CFMutableDictionaryRef match = IOServiceMatching(kIOBlockStorageDriverClass);
    if (match == nullptr)
    {
        return disks;
    }

    io_iterator_t raw_iterator = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, match, &raw_iterator) != KERN_SUCCESS)
    {
        return disks;
    }

    IoObject iterator(raw_iterator);
    while (auto driver = IOIteratorNext(iterator.get()))
    {
        IoObject driver_ref(driver);
        auto properties = disk_properties_from_driver(driver_ref.get());
        if (!properties)
        {
            continue;
        }

        auto disk = mac_disk_sample_from_properties(*properties);
        if (disk)
        {
            disks.push_back(std::move(*disk));
        }
    }

    std::sort(disks.begin(), disks.end(), [](auto const& lhs, auto const& rhs) {
        return lhs.name < rhs.name;
    });
    return disks;
}

} // namespace lt
