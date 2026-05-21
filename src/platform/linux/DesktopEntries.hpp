#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace lt
{

std::optional<StartupEntry> parse_desktop_entry_file(std::filesystem::path const& path, std::string source);
ActionResult set_desktop_entry_hidden(std::filesystem::path const& path, bool hidden);
ActionResult write_desktop_entry_file(std::filesystem::path const& path, std::string const& content);

} // namespace lt
