#pragma once

#include "target/TargetBackend.hpp"

#include <memory>
#include <string>

namespace lt
{

[[nodiscard]] std::unique_ptr<TargetBackend> create_local_target_backend();
[[nodiscard]] std::unique_ptr<TargetBackend> create_ssh_linux_target_backend(std::string ssh_target,
                                                                             std::string remote_oitctl);

} // namespace lt
