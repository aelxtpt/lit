#pragma once

#include "target/TargetBackend.hpp"

namespace lt
{

[[nodiscard]] ActionResult run_linux_disk_action(TargetDiskAction action);

} // namespace lt
