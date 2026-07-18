#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace lt::text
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

} // namespace lt::text
