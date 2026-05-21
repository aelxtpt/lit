#pragma once

#include <string>
#include <vector>

namespace lt
{

struct ColumnSpec
{
    std::string id;
    std::string label;
    bool default_visible = true;
    bool numeric = false;
};

std::vector<ColumnSpec> default_process_columns();
std::vector<ColumnSpec> default_service_columns();
std::vector<ColumnSpec> default_connection_columns();

} // namespace lt
