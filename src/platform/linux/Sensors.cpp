#include "platform/linux/Sensors.hpp"

#include "platform/linux/LinuxHelpers.hpp"

#include <filesystem>

namespace lt
{

SensorsProvider::SensorsProvider(std::filesystem::path hwmon_root) : hwmon_root_(std::move(hwmon_root)) {}

std::vector<SensorSample> SensorsProvider::read_sensors() const
{
    std::vector<SensorSample> sensors;
    std::error_code ec;
    for (auto const& hwmon : std::filesystem::directory_iterator(hwmon_root_, ec))
    {
        if (!hwmon.is_directory())
        {
            continue;
        }
        auto const chip = linux_helpers::trim(
                linux_helpers::read_text_file(hwmon.path() / "name").value_or(hwmon.path().filename().string()));

        for (auto const& entry : std::filesystem::directory_iterator(hwmon.path(), ec))
        {
            auto const file = entry.path().filename().string();
            if (!file.starts_with("temp") || !file.ends_with("_input"))
            {
                continue;
            }
            auto const index = file.substr(4, file.size() - std::string("temp").size() - std::string("_input").size());
            auto const raw = linux_helpers::trim(linux_helpers::read_text_file(entry.path()).value_or("0"));
            auto const milli_c = linux_helpers::parse_i64(raw).value_or(0);
            auto const label = linux_helpers::trim(
                    linux_helpers::read_text_file(hwmon.path() / ("temp" + index + "_label")).value_or("temp" + index));
            sensors.push_back(SensorSample{chip, label, static_cast<double>(milli_c) / 1000.0, "C"});
        }

        for (auto const& entry : std::filesystem::directory_iterator(hwmon.path(), ec))
        {
            auto const file = entry.path().filename().string();
            if (!file.starts_with("fan") || !file.ends_with("_input"))
            {
                continue;
            }
            auto const index = file.substr(3, file.size() - std::string("fan").size() - std::string("_input").size());
            auto const raw = linux_helpers::trim(linux_helpers::read_text_file(entry.path()).value_or("0"));
            auto const rpm = linux_helpers::parse_i64(raw).value_or(0);
            sensors.push_back(SensorSample{chip, "fan" + index, static_cast<double>(rpm), "RPM"});
        }
    }
    return sensors;
}

} // namespace lt
