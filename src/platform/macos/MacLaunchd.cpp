#include "platform/macos/MacLaunchd.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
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
    std::string output;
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

std::string first_output_line(std::string const& output)
{
    auto value = trim(output);
    auto const end = value.find('\n');
    if (end == std::string::npos)
    {
        return value;
    }
    return value.substr(0, end);
}

CommandExit run_argv(std::vector<std::string> const& argv)
{
    if (argv.empty())
    {
        return {127, {}, "empty command"};
    }

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0)
    {
        return {127, {}, std::strerror(errno)};
    }

    pid_t const pid = fork();
    if (pid < 0)
    {
        auto const error = std::strerror(errno);
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return {127, {}, error};
    }

    if (pid == 0)
    {
        close(pipe_fds[0]);
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(pipe_fds[1], STDERR_FILENO);
        close(pipe_fds[1]);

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

    close(pipe_fds[1]);
    std::string output;
    char buffer[4096];
    while (true)
    {
        ssize_t const bytes = read(pipe_fds[0], buffer, sizeof(buffer));
        if (bytes > 0)
        {
            output.append(buffer, static_cast<std::size_t>(bytes));
            continue;
        }
        if (bytes == 0)
        {
            break;
        }
        if (errno == EINTR)
        {
            continue;
        }
        output += "failed to read command output: " + std::string(std::strerror(errno));
        break;
    }
    close(pipe_fds[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0)
    {
        if (errno == EINTR)
        {
            continue;
        }
        return {127, std::move(output), std::strerror(errno)};
    }

    if (WIFEXITED(status))
    {
        return {WEXITSTATUS(status), std::move(output), {}};
    }
    if (WIFSIGNALED(status))
    {
        return {128 + WTERMSIG(status), std::move(output), {}};
    }
    return {1, std::move(output), {}};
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
    auto const output = first_output_line(result.output);
    if (!output.empty())
    {
        return {false, command.failure_message + " (exit " + std::to_string(result.code) + "): " + output};
    }
    return {false, command.failure_message + " (exit " + std::to_string(result.code) + ")"};
}

bool path_is_inside(std::filesystem::path const& path, std::filesystem::path const& root)
{
    auto const path_value = path.native();
    auto root_value = root.native();
    if (root_value.empty())
    {
        return false;
    }
    if (!root_value.ends_with(std::filesystem::path::preferred_separator))
    {
        root_value.push_back(std::filesystem::path::preferred_separator);
    }
    return path_value.starts_with(root_value);
}

std::vector<std::filesystem::path> editable_launchd_roots()
{
    std::vector<std::filesystem::path> roots = {
            "/Library/LaunchAgents",
            "/Library/LaunchDaemons",
    };
    if (char const* home = std::getenv("HOME"))
    {
        roots.push_back(std::filesystem::path(home) / "Library" / "LaunchAgents");
    }
    return roots;
}

std::optional<std::filesystem::path> create_temp_plist(std::string const& content, std::string& error)
{
    std::error_code ec;
    auto const temp_dir = std::filesystem::temp_directory_path(ec);
    if (ec)
    {
        error = "cannot locate temporary directory: " + ec.message();
        return std::nullopt;
    }

    auto pattern = (temp_dir / "oit-launchd-XXXXXX.plist").string();
    std::vector<char> writable_pattern(pattern.begin(), pattern.end());
    writable_pattern.push_back('\0');
    int const fd = mkstemps(writable_pattern.data(), 6);
    if (fd < 0)
    {
        error = "cannot create temporary plist: " + std::string(std::strerror(errno));
        return std::nullopt;
    }

    std::size_t offset = 0;
    while (offset < content.size())
    {
        ssize_t const bytes = write(fd, content.data() + offset, content.size() - offset);
        if (bytes > 0)
        {
            offset += static_cast<std::size_t>(bytes);
            continue;
        }
        if (bytes < 0 && errno == EINTR)
        {
            continue;
        }

        error = "cannot write temporary plist: " + std::string(std::strerror(errno));
        close(fd);
        std::filesystem::remove(writable_pattern.data(), ec);
        return std::nullopt;
    }

    if (close(fd) != 0)
    {
        error = "cannot close temporary plist: " + std::string(std::strerror(errno));
        std::filesystem::remove(writable_pattern.data(), ec);
        return std::nullopt;
    }

    return std::filesystem::path(writable_pattern.data());
}

bool validate_launchd_plist_content(std::filesystem::path const& path, std::string const& content, std::string& error)
{
    auto const trimmed = trim(content);
    if (trimmed.empty())
    {
        error = "launchd plist content is empty";
        return false;
    }
    if (content.size() > 512U * 1024U)
    {
        error = "launchd plist content is too large";
        return false;
    }
    if (content.find('\0') != std::string::npos)
    {
        error = "launchd plist content must be text";
        return false;
    }

    auto const expected_label = launchd_label_from_plist_path(path);
    if (!expected_label)
    {
        error = "macOS startup actions require a safe launchd plist path";
        return false;
    }

    auto temp_path = create_temp_plist(content, error);
    if (!temp_path)
    {
        return false;
    }

    std::error_code ec;
    auto const cleanup = [&]() { std::filesystem::remove(*temp_path, ec); };

    auto const lint = run_argv({"/usr/bin/plutil", "-lint", "-s", temp_path->string()});
    if (lint.code != 0)
    {
        auto const output = first_output_line(lint.output);
        error = "invalid launchd plist content";
        if (!output.empty())
        {
            error += ": " + output;
        }
        cleanup();
        return false;
    }

    auto const label_result = run_argv({"/usr/bin/plutil", "-extract", "Label", "raw", "-o", "-", temp_path->string()});
    if (label_result.code != 0)
    {
        error = "launchd plist Label is missing";
        cleanup();
        return false;
    }

    auto const label = trim(label_result.output);
    if (!is_safe_launchd_label(label))
    {
        error = "launchd plist Label is not safe";
        cleanup();
        return false;
    }
    if (label != *expected_label)
    {
        error = "launchd plist Label must match file name " + *expected_label;
        cleanup();
        return false;
    }

    cleanup();
    return true;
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

bool is_editable_launchd_plist_path(std::filesystem::path const& path)
{
    auto const label = launchd_label_from_plist_path(path);
    if (!label)
    {
        return false;
    }

    std::error_code ec;
    auto const canonical_path = std::filesystem::canonical(path, ec);
    if (ec || !std::filesystem::is_regular_file(canonical_path, ec))
    {
        return false;
    }

    for (auto const& root : editable_launchd_roots())
    {
        auto const canonical_root = std::filesystem::canonical(root, ec);
        if (ec)
        {
            ec.clear();
            continue;
        }
        if (path_is_inside(canonical_path, canonical_root))
        {
            return true;
        }
    }

    return false;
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
        error = "macOS launchd plist save is handled without launchctl";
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
    if (request.action == TargetStartupAction::save)
    {
        return write_launchd_plist_file(request.path, request.content);
    }

    std::string error;
    auto const command = build_launchd_startup_command(request, error);
    if (!command)
    {
        return {false, error};
    }
    return run_command(*command);
}

ActionResult write_launchd_plist_file(std::filesystem::path const& path, std::string const& content)
{
    if (!is_editable_launchd_plist_path(path))
    {
        return {false, "launchd plist path is not editable through OIT: " + path.string()};
    }

    std::string error;
    if (!validate_launchd_plist_content(path, content, error))
    {
        return {false, error};
    }

    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        return {false, "cannot write launchd plist: " + path.string()};
    }
    file << content;
    if (!content.ends_with('\n'))
    {
        file << '\n';
    }
    if (!file)
    {
        return {false, "failed writing launchd plist: " + path.string()};
    }
    return {true, "saved " + path.string()};
}

} // namespace lt
