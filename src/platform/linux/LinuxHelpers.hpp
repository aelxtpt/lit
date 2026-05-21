#pragma once

#include <array>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <vector>

namespace lt::linux_helpers
{

inline std::string trim(std::string value)
{
    auto const start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return {};
    }
    auto const end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

inline std::optional<std::string> read_text_file(std::filesystem::path const& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
    {
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

inline std::vector<std::string> read_lines(std::filesystem::path const& path)
{
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line))
    {
        lines.push_back(line);
    }
    return lines;
}

inline std::vector<std::string> split_ws(std::string_view input)
{
    std::istringstream stream{std::string(input)};
    std::vector<std::string> out;
    std::string value;
    while (stream >> value)
    {
        out.push_back(value);
    }
    return out;
}

inline std::optional<uint64_t> parse_u64(std::string_view value, int base = 10)
{
    try
    {
        std::size_t consumed = 0;
        auto const parsed = std::stoull(std::string(value), &consumed, base);
        if (consumed != value.size())
        {
            return std::nullopt;
        }
        return parsed;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

inline std::optional<int64_t> parse_i64(std::string_view value, int base = 10)
{
    try
    {
        std::size_t consumed = 0;
        auto const parsed = std::stoll(std::string(value), &consumed, base);
        if (consumed != value.size())
        {
            return std::nullopt;
        }
        return parsed;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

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
