#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace lt
{

struct GuiElevationCommand
{
    std::vector<std::string> argv;
};

[[nodiscard]] GuiElevationCommand build_gui_elevation_command(std::filesystem::path const& gui_executable);
[[nodiscard]] int relaunch_gui_as_administrator();

} // namespace lt
