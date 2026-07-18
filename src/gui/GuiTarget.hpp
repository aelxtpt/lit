#pragma once

#include "target/TargetBackend.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lt
{

using TargetBackendFactory = std::function<std::unique_ptr<TargetBackend>()>;

struct GuiTargetConfig
{
    bool help = false;
    std::optional<std::string> ssh_target;
    std::string remote_oitctl = "oitctl";
    std::vector<std::string> errors;
};

[[nodiscard]] GuiTargetConfig parse_gui_target_args(int argc, char** argv);
[[nodiscard]] std::string gui_target_help();
[[nodiscard]] std::string gui_target_label(GuiTargetConfig const& config);
[[nodiscard]] TargetBackendFactory make_target_backend_factory(GuiTargetConfig const& config);

} // namespace lt
