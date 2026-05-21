#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <vector>

namespace lt
{

class SensorsProvider
{
public:
    explicit SensorsProvider(std::filesystem::path hwmon_root = "/sys/class/hwmon");
    [[nodiscard]] std::vector<SensorSample> read_sensors() const;

private:
    std::filesystem::path hwmon_root_;
};

} // namespace lt
