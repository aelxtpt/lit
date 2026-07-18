#include "Test.hpp"
#include "platform/macos/MacSensors.hpp"

namespace lt::test
{
namespace
{

void builds_power_source_temperature_sensor()
{
    MacPowerSourceSensorProperties properties;
    properties.name = "InternalBattery-0";
    properties.type = "InternalBattery";
    properties.temperature_celsius = 31.5;

    auto const sample = mac_sensor_sample_from_power_source(properties);
    require(sample.has_value(), "power source temperature should produce a sensor sample");
    require(sample->chip == "InternalBattery", "power source sensor chip mismatch");
    require(sample->label == "InternalBattery-0 temperature", "power source sensor label mismatch");
    require(sample->value == 31.5, "power source sensor value mismatch");
    require(sample->unit == "C", "power source sensor unit mismatch");
}

void skips_missing_or_absent_power_source_temperature()
{
    MacPowerSourceSensorProperties missing_temperature;
    missing_temperature.name = "Battery";
    require(!mac_sensor_sample_from_power_source(missing_temperature).has_value(),
            "missing power source temperature should not produce a sensor");

    MacPowerSourceSensorProperties absent;
    absent.name = "Battery";
    absent.temperature_celsius = 30.0;
    absent.present = false;
    require(!mac_sensor_sample_from_power_source(absent).has_value(),
            "absent power source should not produce a sensor");
}

void uses_power_source_fallback_labels()
{
    MacPowerSourceSensorProperties properties;
    properties.temperature_celsius = 25.0;

    auto const sample = mac_sensor_sample_from_power_source(properties);
    require(sample.has_value(), "anonymous power source temperature should produce a sensor");
    require(sample->chip == "power-source", "power source fallback chip mismatch");
    require(sample->label == "Temperature", "power source fallback label mismatch");
}

void builds_thermal_warning_level_sensor()
{
    auto const sample = mac_sensor_sample_from_thermal_warning_level(5);

    require(sample.chip == "system-thermal", "thermal warning chip mismatch");
    require(sample.label == "Thermal warning level", "thermal warning label mismatch");
    require(sample.value == 5.0, "thermal warning value mismatch");
    require(sample.unit == "level", "thermal warning unit mismatch");
}

} // namespace

void mac_sensors_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac sensors builds power source temperature sensor", builds_power_source_temperature_sensor});
    cases.push_back({"mac sensors skips missing power source temperature",
                     skips_missing_or_absent_power_source_temperature});
    cases.push_back({"mac sensors uses fallback labels", uses_power_source_fallback_labels});
    cases.push_back({"mac sensors builds thermal warning level sensor", builds_thermal_warning_level_sensor});
}

} // namespace lt::test
