#pragma once

#include "core/FileIO.hpp"
#include "core/Text.hpp"

#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace lt::linux_helpers
{

using file_io::read_lines;
using file_io::read_text_file;
using text::parse_i64;
using text::parse_u64;
using text::split_ws;
using text::trim;

inline std::string read_symlink_string(std::filesystem::path const& path)
{
    std::error_code ec;
    auto const target = std::filesystem::read_symlink(path, ec);
    if (ec)
    {
        return {};
    }
    return target.string();
}

inline std::vector<std::string> run_command_lines(std::string const& command)
{
    std::vector<std::string> lines;
    std::array<char, 4096> buffer{};
    FILE* pipe = popen(command.c_str(), "r");
    if (pipe == nullptr)
    {
        return lines;
    }
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr)
    {
        lines.emplace_back(trim(buffer.data()));
    }
    (void)pclose(pipe);
    return lines;
}

inline bool safe_system_identifier(std::string_view value)
{
    if (value.empty())
    {
        return false;
    }
    for (char const c : value)
    {
        bool const ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                        c == '-' || c == '.' || c == '@' || c == ':';
        if (!ok)
        {
            return false;
        }
    }
    return true;
}

} // namespace lt::linux_helpers
