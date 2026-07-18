#include "platform/macos/MacSensors.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>

#include <cmath>
#include <optional>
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

    if (!std::isfinite(number))
    {
        return std::nullopt;
    }

    return number;
}

bool cf_bool_value(CFTypeRef value, bool fallback)
{
    if (value == nullptr || CFGetTypeID(value) != CFBooleanGetTypeID())
    {
        return fallback;
    }

    return CFBooleanGetValue(static_cast<CFBooleanRef>(value));
}

MacPowerSourceSensorProperties properties_from_power_source(CFDictionaryRef description)
{
    MacPowerSourceSensorProperties properties;
    properties.name = cf_string_value(CFDictionaryGetValue(description, CFSTR(kIOPSNameKey)));
    properties.type = cf_string_value(CFDictionaryGetValue(description, CFSTR(kIOPSTypeKey)));
    properties.temperature_celsius = cf_double_value(CFDictionaryGetValue(description, CFSTR(kIOPSTemperatureKey)));
    properties.present = cf_bool_value(CFDictionaryGetValue(description, CFSTR(kIOPSIsPresentKey)), true);
    return properties;
}

} // namespace

std::optional<SensorSample> mac_sensor_sample_from_power_source(MacPowerSourceSensorProperties const& properties)
{
    if (!properties.present || !properties.temperature_celsius)
    {
        return std::nullopt;
    }

    SensorSample sample;
    sample.chip = properties.type.empty() ? "power-source" : properties.type;
    sample.label = properties.name.empty() ? "Temperature" : properties.name + " temperature";
    sample.value = *properties.temperature_celsius;
    sample.unit = "C";
    return sample;
}

SensorSample mac_sensor_sample_from_thermal_warning_level(uint32_t level)
{
    SensorSample sample;
    sample.chip = "system-thermal";
    sample.label = "Thermal warning level";
    sample.value = static_cast<double>(level);
    sample.unit = "level";
    return sample;
}

std::vector<SensorSample> MacSensorsProvider::read_sensors() const
{
    std::vector<SensorSample> sensors;
    uint32_t thermal_level = 0;
    if (IOPMGetThermalWarningLevel(&thermal_level) == kIOReturnSuccess)
    {
        sensors.push_back(mac_sensor_sample_from_thermal_warning_level(thermal_level));
    }

    CfObject snapshot(IOPSCopyPowerSourcesInfo());
    if (snapshot.get() == nullptr)
    {
        return sensors;
    }

    CfObject list(IOPSCopyPowerSourcesList(snapshot.get()));
    if (list.get() == nullptr || CFGetTypeID(list.get()) != CFArrayGetTypeID())
    {
        return sensors;
    }

    auto const array = static_cast<CFArrayRef>(list.get());
    for (CFIndex index = 0; index < CFArrayGetCount(array); ++index)
    {
        auto const source = CFArrayGetValueAtIndex(array, index);
        auto const description = IOPSGetPowerSourceDescription(snapshot.get(), source);
        if (description == nullptr)
        {
            continue;
        }

        auto sample = mac_sensor_sample_from_power_source(properties_from_power_source(description));
        if (!sample)
        {
            continue;
        }

        sensors.push_back(std::move(*sample));
    }

    return sensors;
}

} // namespace lt
