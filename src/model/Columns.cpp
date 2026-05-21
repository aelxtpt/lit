#include "model/Columns.hpp"

namespace lt
{

std::vector<ColumnSpec> default_process_columns()
{
    return {
            {"pid", "PID", true, true},
            {"name", "Name", true, false},
            {"user", "User", true, false},
            {"state", "State", true, false},
            {"cpu", "CPU %", true, true},
            {"rss", "Memory", true, true},
            {"read_rate", "Read/s", true, true},
            {"write_rate", "Write/s", true, true},
            {"fds", "FDs", true, true},
            {"threads", "Threads", true, true},
            {"priority", "Priority", false, true},
            {"nice", "Nice", false, true},
            {"exe", "Executable", false, false},
            {"command", "Command", false, false},
            {"cgroup", "Cgroup", false, false},
    };
}

std::vector<ColumnSpec> default_service_columns()
{
    return {
            {"name", "Unit", true, false},
            {"kind", "Kind", true, false},
            {"load", "Load", true, false},
            {"active", "Active", true, false},
            {"sub", "Sub", true, false},
            {"description", "Description", true, false},
    };
}

std::vector<ColumnSpec> default_connection_columns()
{
    return {
            {"protocol", "Proto", true, false},
            {"local", "Local", true, false},
            {"remote", "Remote", true, false},
            {"state", "State", true, false},
            {"pid", "PID", true, true},
            {"process", "Process", true, false},
    };
}

} // namespace lt
