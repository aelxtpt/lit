#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace lt
{

struct Rgba
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 255;
};

struct Theme
{
    std::string name;
    Rgba background;
    Rgba text;
    Rgba accent;
    Rgba warning;
    Rgba danger;
};

std::vector<Theme> built_in_themes();

} // namespace lt
