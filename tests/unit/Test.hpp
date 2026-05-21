#pragma once

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace lt::test
{

using TestFn = void (*)();

struct Case
{
    std::string name;
    TestFn fn = nullptr;
};

inline void require(bool condition, std::string const& message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

inline int run(std::vector<Case> const& cases)
{
    int failed = 0;
    for (auto const& test : cases)
    {
        try
        {
            test.fn();
            std::cout << "[PASS] " << test.name << "\n";
        }
        catch (std::exception const& error)
        {
            ++failed;
            std::cerr << "[FAIL] " << test.name << ": " << error.what() << "\n";
        }
    }
    return failed == 0 ? 0 : 1;
}

} // namespace lt::test
