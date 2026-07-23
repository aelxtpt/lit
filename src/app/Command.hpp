#pragma once

#include "target/TargetActionProtocol.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lt
{

struct CommandLineOptions
{
    bool help = false;
    bool version = false;
    bool once = true;
    bool watch = false;
    bool json = false;
    bool snapshot_wire = false;
    bool process_details_wire = false;
    bool service_details_wire = false;
    bool include_services = true;
    bool include_startup = true;
    bool include_connections = true;
    std::optional<std::string> ssh_target;
    std::optional<TargetActionCommand> action;
    std::string remote_oitctl = "oitctl";
    Pid process_details_pid = 0;
    UnitName service_details_unit;
    std::string service_details_scope = "system";
    std::size_t service_details_journal_lines = 80;
    std::size_t process_limit = 30;
    bool show_kernel_processes = true;
    int refresh_ms = 1000;
    std::vector<std::string> errors;
};

CommandLineOptions parse_command_line(int argc, char** argv);
std::string command_line_help();

} // namespace lt
