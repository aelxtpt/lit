#pragma once

#include <iomanip>
#include <ostream>
#include <string>

namespace lt::ui
{

inline void write_cell(std::ostream& out, std::string const& value, int width)
{
    if (static_cast<int>(value.size()) > width)
    {
        out << value.substr(0, static_cast<std::size_t>(width - 1)) << ' ';
        return;
    }
    out << std::left << std::setw(width) << value;
}

} // namespace lt::ui
