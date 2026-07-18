#pragma once

#include <filesystem>

namespace lt
{

[[nodiscard]] bool set_macos_application_icon(std::filesystem::path const& path);

} // namespace lt
