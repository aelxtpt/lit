#pragma once

#include <filesystem>
#include <optional>

namespace lt::process
{

[[nodiscard]] std::optional<std::filesystem::path> executable_path();
[[nodiscard]] bool has_administrator_privileges();

} // namespace lt::process
