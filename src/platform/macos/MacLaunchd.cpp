#include "platform/macos/MacLaunchd.hpp"

#include <cerrno>
#include <cstring>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace lt
{
namespace
{

struct CommandExit
{
    int code = 1;
    std::string error;
};

std::string trim(std::string value)
{
    auto const start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return {};
    }

    auto const end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

std::string lowercase(std::string value)
{
    for (char& c : value)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return value;
}

std::optional<std::pair<std::string, std::string>> parse_launchd_assignment(std::string const& line)
{
    auto const separator = line.find('=');
    if (separator == std::string::npos)
    {
        return std::nullopt;
    }

    auto key = trim(line.substr(0, separator));
    auto value = trim(line.substr(separator + 1));
    if (key.empty() || value == "{")
    {
        return std::nullopt;
    }
    return std::pair{std::move(key), std::move(value)};
}

std::string unsupported_launchd_semantics(std::string_view action)
{
    return "macOS launchd does not support systemd " + std::string(action) + " semantics";
}

CommandExit run_argv(std::vector<std::string> const& argv)
{
    if (argv.empty())
    {
        return {127, "empty command"};
    }

    pid_t const pid = fork();
    if (pid < 0)
    {
        return {127, std::strerror(errno)};
    }

    if (pid == 0)
    {
        std::vector<char*> raw_argv;
        raw_argv.reserve(argv.size() + 1);
        for (auto const& arg : argv)
        {
            raw_argv.push_back(const_cast<char*>(arg.c_str()));
        }
        raw_argv.push_back(nullptr);
        execv(raw_argv.front(), raw_argv.data());
        _exit(errno == ENOENT ? 127 : 126);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno == EINTR)
        {
            continue;
        }
        return {127, std::strerror(errno)};
    }

    if (WIFEXITED(status))
    {
        return {WEXITSTATUS(status), {}};
    }
    if (WIFSIGNALED(status))
    {
        return {128 + WTERMSIG(status), {}};
    }
    return {1, {}};
}

ActionResult run_command(MacLaunchdCommand const& command)
{
    auto const result = run_argv(command.argv);
    if (result.code == 0)
    {
        return {true, command.success_message};
    }
    if (!result.error.empty())
    {
        return {false, command.failure_message + ": " + result.error};
    }
    return {false, command.failure_message + " (exit " + std::to_string(result.code) + ")"};
}

std::optional<MacLaunchdCommand> launchd_service_command(std::string_view label,
                                                         std::string_view scope,
                                                         TargetServiceAction action,
                                                         std::string& error)
{
    if (!is_safe_launchd_label(label))
    {
        error = "refusing unsafe launchd label";
        return std::nullopt;
    }

    auto const target = launchd_target(scope, label);
    auto const unit_label = std::string(scope) + " launchd service " + std::string(label);
    switch (action)
    {
        case TargetServiceAction::start:
            return MacLaunchdCommand{{"/bin/launchctl", "kickstart", target},
                                     "start requested for " + unit_label,
                                     "start failed for " + unit_label};
        case TargetServiceAction::stop:
            return MacLaunchdCommand{{"/bin/launchctl", "kill", "TERM", target},
                                     "TERM sent to " + unit_label,
                                     "stop failed for " + unit_label};
        case TargetServiceAction::restart:
            return MacLaunchdCommand{{"/bin/launchctl", "kickstart", "-k", target},
                                     "restart requested for " + unit_label,
                                     "restart failed for " + unit_label};
        case TargetServiceAction::reload:
            return MacLaunchdCommand{{"/bin/launchctl", "kickstart", "-k", target},
                                     "reload mapped to launchd kickstart for " + unit_label,
                                     "reload failed for " + unit_label};
        case TargetServiceAction::enable:
            return MacLaunchdCommand{{"/bin/launchctl", "enable", target},
                                     "enabled " + unit_label,
                                     "enable failed for " + unit_label};
        case TargetServiceAction::disable:
            return MacLaunchdCommand{{"/bin/launchctl", "disable", target},
                                     "disabled " + unit_label,
                                     "disable failed for " + unit_label};
        case TargetServiceAction::mask:
            error = unsupported_launchd_semantics("mask");
            return std::nullopt;
        case TargetServiceAction::unmask:
            error = unsupported_launchd_semantics("unmask");
            return std::nullopt;
        case TargetServiceAction::preset:
            error = unsupported_launchd_semantics("preset");
            return std::nullopt;
    }

    error = "unknown launchd action";
    return std::nullopt;
}

} // namespace

bool is_safe_launchd_label(std::string_view value)
{
    if (value.empty())
    {
        return false;
    }

    for (char const c : value)
    {
        bool const ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                        c == '-' || c == '.';
        if (!ok)
        {
            return false;
        }
    }

    return true;
}

std::string launchd_domain_for_scope(std::string_view scope)
{
    if (scope == "system" || scope == "launch-daemon" || scope == "launch-daemon-system")
    {
        return "system";
    }
    return "gui/" + std::to_string(getuid());
}

std::string launchd_scope_for_plist_path(std::filesystem::path const& path)
{
    auto const value = path.lexically_normal().string();
    if (value.find("/LaunchDaemons/") != std::string::npos)
    {
        return "system";
    }
    return "user";
}

std::string launchd_target(std::string_view scope, std::string_view label)
{
    return launchd_domain_for_scope(scope) + "/" + std::string(label);
}

std::optional<std::string> launchd_label_from_plist_path(std::filesystem::path const& path)
{
    if (path.empty() || path.extension() != ".plist")
    {
        return std::nullopt;
    }

    auto label = path.stem().string();
    if (!is_safe_launchd_label(label))
    {
        return std::nullopt;
    }

    return label;
}

std::map<std::string, bool> parse_launchd_enabled_states(std::vector<std::string> const& lines)
{
    std::map<std::string, bool> states;
    for (auto const& line : lines)
    {
        auto const label_begin = line.find('"');
        if (label_begin == std::string::npos)
        {
            continue;
        }

        auto const label_end = line.find('"', label_begin + 1);
        if (label_end == std::string::npos)
        {
            continue;
        }

        auto const arrow = line.find("=>", label_end + 1);
        if (arrow == std::string::npos)
        {
            continue;
        }

        auto const label = line.substr(label_begin + 1, label_end - label_begin - 1);
        auto const state = trim(line.substr(arrow + 2));
        if (state == "enabled")
        {
            states[label] = true;
        }
        else if (state == "disabled")
        {
            states[label] = false;
        }
    }

    return states;
}

void apply_launchd_print_details(ServiceDetails& details, std::vector<std::string> const& lines)
{
    for (auto const& line : lines)
    {
        auto const assignment = parse_launchd_assignment(line);
        if (!assignment)
        {
            continue;
        }

        auto const& key = assignment->first;
        auto const& value = assignment->second;
        if (key == "path")
        {
            details.fragment_path = value;
        }
        else if (key == "type")
        {
            details.unit_file_state = value;
        }
        else if (key == "program")
        {
            details.source_path = value;
        }
        else if (key == "state")
        {
            auto const state = lowercase(value);
            details.sub_state = value;
            if (state == "running")
            {
                details.active_state = "active";
            }
            else if (state == "not running" || state == "exited")
            {
                details.active_state = "inactive";
            }
            else
            {
                details.active_state = value;
            }
        }
        else if (key == "pid")
        {
            details.main_pid = value;
        }
        else if (key == "last exit code")
        {
            details.exec_main_status = value;
        }
    }
}

std::optional<MacLaunchdCommand> build_launchd_service_command(TargetServiceActionRequest const& request,
                                                               std::string& error)
{
    error.clear();
    return launchd_service_command(request.unit, request.scope, request.action, error);
}

std::optional<MacLaunchdCommand> build_launchd_startup_command(TargetStartupActionRequest const& request,
                                                               std::string& error)
{
    error.clear();
    auto const path = std::filesystem::path(request.path);
    auto const label = launchd_label_from_plist_path(path);
    if (!label)
    {
        error = "macOS startup actions require a safe launchd plist path";
        return std::nullopt;
    }

    if (request.action == TargetStartupAction::save)
    {
        error = "macOS launchd plist editing is not implemented safely yet";
        return std::nullopt;
    }

    auto service_request =
            TargetServiceActionRequest{request.action == TargetStartupAction::enable ? TargetServiceAction::enable
                                                                                      : TargetServiceAction::disable,
                                       *label,
                                       launchd_scope_for_plist_path(path)};
    return launchd_service_command(service_request.unit, service_request.scope, service_request.action, error);
}

ActionResult run_launchd_service_action(TargetServiceActionRequest const& request)
{
    std::string error;
    auto const command = build_launchd_service_command(request, error);
    if (!command)
    {
        return {false, error};
    }
    return run_command(*command);
}

ActionResult run_launchd_startup_action(TargetStartupActionRequest const& request)
{
    std::string error;
    auto const command = build_launchd_startup_command(request, error);
    if (!command)
    {
        return {false, error};
    }
    return run_command(*command);
}

} // namespace lt
