#pragma once

#include "target/TargetBackend.hpp"

#include <memory>

namespace lt
{

[[nodiscard]] std::unique_ptr<TargetBackend> create_local_target_backend();

} // namespace lt
