#pragma once

#include "model/Types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lt
{

struct MacPowerSourceSensorProperties
{
    std::string name;
    std::string type;
    std::optional<double> temperature_celsius;
    bool present = true;
};

[[nodiscard]] std::optional<SensorSample>
mac_sensor_sample_from_power_source(MacPowerSourceSensorProperties const& properties);

class MacSensorsProvider
{
public:
    [[nodiscard]] std::vector<SensorSample> read_sensors() const;
};

} // namespace lt
