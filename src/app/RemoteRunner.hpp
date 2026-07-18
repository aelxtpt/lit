#pragma once

#include "app/Command.hpp"

#include <string>
#include <vector>

namespace lt
{

[[nodiscard]] std::vector<std::string> build_remote_oitctl_argv(CommandLineOptions const& options);
[[nodiscard]] int run_remote_oitctl(CommandLineOptions const& options);

} // namespace lt
