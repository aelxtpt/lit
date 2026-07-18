#include "target/TargetActionProtocol.hpp"

#include <charconv>
#include <sstream>
#include <utility>

namespace lt
{
namespace
{

std::optional<int> parse_int(std::string_view value)
{
    int parsed = 0;
    auto const* first = value.data();
    auto const* last = value.data() + value.size();
    auto const result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last)
    {
        return std::nullopt;
    }
    return parsed;
}

void append_base_action(std::vector<std::string>& argv,
                        std::string const& remote_oitctl,
                        std::string_view kind,
                        std::string const& action)
{
    argv.push_back(remote_oitctl);
    argv.push_back(std::string(remote_action_flag));
    argv.push_back(std::string(kind));
    argv.push_back(action);
}

} // namespace

std::optional<TargetProcessAction> parse_target_process_action(std::string_view value)
{
    if (value == "terminate")
    {
        return TargetProcessAction::terminate;
    }
    if (value == "kill")
    {
        return TargetProcessAction::kill;
    }
    if (value == "terminate-tree")
    {
        return TargetProcessAction::terminate_tree;
    }
    if (value == "kill-tree")
    {
        return TargetProcessAction::kill_tree;
    }
    if (value == "terminate-group")
    {
        return TargetProcessAction::terminate_group;
    }
    if (value == "kill-group")
    {
        return TargetProcessAction::kill_group;
    }
    if (value == "stop")
    {
        return TargetProcessAction::stop;
    }
    if (value == "resume")
    {
        return TargetProcessAction::resume;
    }
    if (value == "freeze-cgroup")
    {
        return TargetProcessAction::freeze_cgroup;
    }
    if (value == "thaw-cgroup")
    {
        return TargetProcessAction::thaw_cgroup;
    }
    if (value == "set-priority")
    {
        return TargetProcessAction::set_priority;
    }
    if (value == "set-affinity")
    {
        return TargetProcessAction::set_affinity;
    }
    return std::nullopt;
}

std::optional<TargetServiceAction> parse_target_service_action(std::string_view value)
{
    if (value == "start")
    {
        return TargetServiceAction::start;
    }
    if (value == "stop")
    {
        return TargetServiceAction::stop;
    }
    if (value == "restart")
    {
        return TargetServiceAction::restart;
    }
    if (value == "reload")
    {
        return TargetServiceAction::reload;
    }
    if (value == "enable")
    {
        return TargetServiceAction::enable;
    }
    if (value == "disable")
    {
        return TargetServiceAction::disable;
    }
    if (value == "mask")
    {
        return TargetServiceAction::mask;
    }
    if (value == "unmask")
    {
        return TargetServiceAction::unmask;
    }
    if (value == "preset")
    {
        return TargetServiceAction::preset;
    }
    return std::nullopt;
}

std::optional<TargetDiskAction> parse_target_disk_action(std::string_view value)
{
    if (value == "sync-all")
    {
        return TargetDiskAction::sync_all;
    }
    if (value == "trim-ssds")
    {
        return TargetDiskAction::trim_ssds;
    }
    if (value == "drop-caches")
    {
        return TargetDiskAction::drop_caches;
    }
    return std::nullopt;
}

std::optional<TargetStartupAction> parse_target_startup_action(std::string_view value)
{
    if (value == "enable")
    {
        return TargetStartupAction::enable;
    }
    if (value == "disable")
    {
        return TargetStartupAction::disable;
    }
    if (value == "save")
    {
        return TargetStartupAction::save;
    }
    return std::nullopt;
}

std::string target_process_action_token(TargetProcessAction action)
{
    switch (action)
    {
        case TargetProcessAction::terminate:
            return "terminate";
        case TargetProcessAction::kill:
            return "kill";
        case TargetProcessAction::terminate_tree:
            return "terminate-tree";
        case TargetProcessAction::kill_tree:
            return "kill-tree";
        case TargetProcessAction::terminate_group:
            return "terminate-group";
        case TargetProcessAction::kill_group:
            return "kill-group";
        case TargetProcessAction::stop:
            return "stop";
        case TargetProcessAction::resume:
            return "resume";
        case TargetProcessAction::freeze_cgroup:
            return "freeze-cgroup";
        case TargetProcessAction::thaw_cgroup:
            return "thaw-cgroup";
        case TargetProcessAction::set_priority:
            return "set-priority";
        case TargetProcessAction::set_affinity:
            return "set-affinity";
    }
    return "unknown";
}

std::string target_service_action_token(TargetServiceAction action)
{
    switch (action)
    {
        case TargetServiceAction::start:
            return "start";
        case TargetServiceAction::stop:
            return "stop";
        case TargetServiceAction::restart:
            return "restart";
        case TargetServiceAction::reload:
            return "reload";
        case TargetServiceAction::enable:
            return "enable";
        case TargetServiceAction::disable:
            return "disable";
        case TargetServiceAction::mask:
            return "mask";
        case TargetServiceAction::unmask:
            return "unmask";
        case TargetServiceAction::preset:
            return "preset";
    }
    return "unknown";
}

std::string target_startup_action_token(TargetStartupAction action)
{
    switch (action)
    {
        case TargetStartupAction::enable:
            return "enable";
        case TargetStartupAction::disable:
            return "disable";
        case TargetStartupAction::save:
            return "save";
    }
    return "unknown";
}

std::string target_disk_action_token(TargetDiskAction action)
{
    switch (action)
    {
        case TargetDiskAction::sync_all:
            return "sync-all";
        case TargetDiskAction::trim_ssds:
            return "trim-ssds";
        case TargetDiskAction::drop_caches:
            return "drop-caches";
    }
    return "unknown";
}

std::optional<std::vector<int>> parse_cpu_list(std::string_view value)
{
    if (value.empty())
    {
        return std::nullopt;
    }

    std::vector<int> cpus;
    std::size_t start = 0;
    while (start <= value.size())
    {
        auto const comma = value.find(',', start);
        auto const end = comma == std::string_view::npos ? value.size() : comma;
        auto const token = value.substr(start, end - start);
        auto const parsed = parse_int(token);
        if (!parsed || *parsed < 0)
        {
            return std::nullopt;
        }
        cpus.push_back(*parsed);
        if (comma == std::string_view::npos)
        {
            break;
        }
        start = comma + 1;
    }

    return cpus.empty() ? std::nullopt : std::optional<std::vector<int>>(std::move(cpus));
}

std::string cpu_list_token(std::vector<int> const& cpus)
{
    std::ostringstream out;
    bool first = true;
    for (auto const cpu : cpus)
    {
        if (!first)
        {
            out << ',';
        }
        first = false;
        out << cpu;
    }
    return out.str();
}

ActionResult run_target_action(TargetBackend const& target, TargetActionCommand const& command)
{
    switch (command.kind)
    {
        case TargetActionKind::process:
            return target.run_process_action(command.process);
        case TargetActionKind::service:
            return target.run_service_action(command.service);
        case TargetActionKind::service_override:
            return target.write_service_override(command.service_override.unit,
                                                 command.service_override.scope,
                                                 command.service_override.content);
        case TargetActionKind::startup:
            return target.run_startup_action(command.startup);
        case TargetActionKind::disk:
            return target.run_disk_action(command.disk);
        case TargetActionKind::none:
            break;
    }
    return {false, "no remote action requested"};
}

std::vector<std::string>
build_remote_process_action_argv(std::string const& remote_oitctl, TargetProcessActionRequest const& request)
{
    std::vector<std::string> argv;
    append_base_action(argv, remote_oitctl, "process", target_process_action_token(request.action));
    argv.push_back("--pid");
    argv.push_back(std::to_string(request.pid));
    if (request.action == TargetProcessAction::set_priority)
    {
        argv.push_back("--nice");
        argv.push_back(std::to_string(request.nice));
    }
    if (request.action == TargetProcessAction::set_affinity)
    {
        argv.push_back("--cpus");
        argv.push_back(cpu_list_token(request.cpus));
    }
    return argv;
}

std::vector<std::string>
build_remote_service_action_argv(std::string const& remote_oitctl, TargetServiceActionRequest const& request)
{
    std::vector<std::string> argv;
    append_base_action(argv, remote_oitctl, "service", target_service_action_token(request.action));
    argv.push_back("--unit");
    argv.push_back(request.unit);
    argv.push_back("--scope");
    argv.push_back(request.scope);
    return argv;
}

std::vector<std::string>
build_remote_service_override_argv(std::string const& remote_oitctl, UnitName const& name, std::string const& scope)
{
    std::vector<std::string> argv;
    append_base_action(argv, remote_oitctl, "service-override", "write");
    argv.push_back("--unit");
    argv.push_back(name);
    argv.push_back("--scope");
    argv.push_back(scope);
    argv.push_back("--stdin");
    return argv;
}

std::vector<std::string>
build_remote_startup_action_argv(std::string const& remote_oitctl, TargetStartupActionRequest const& request)
{
    std::vector<std::string> argv;
    append_base_action(argv, remote_oitctl, "startup", target_startup_action_token(request.action));
    argv.push_back("--path");
    argv.push_back(request.path);
    if (request.action == TargetStartupAction::save)
    {
        argv.push_back("--stdin");
    }
    return argv;
}

std::vector<std::string> build_remote_disk_action_argv(std::string const& remote_oitctl, TargetDiskAction action)
{
    std::vector<std::string> argv;
    append_base_action(argv, remote_oitctl, "disk", target_disk_action_token(action));
    return argv;
}

} // namespace lt
