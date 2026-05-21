#pragma once

#include "model/Types.hpp"

#include <vector>

namespace lt
{

void assign_severity_scores(std::vector<ProcessRow>& rows, uint64_t total_memory_bytes);

} // namespace lt
