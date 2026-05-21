#include "platform/linux/Systemd.hpp"

#include "platform/linux/LinuxHelpers.hpp"

#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <sstream>
#include <sys/wait.h>
#include <utility>

namespace lt
{

namespace
{

std::string unit_kind(std::string const& name)
{
    auto const dot = name.rfind('.');
    if (dot == std::string::npos)
    {
        return "unit";
    }
    return name.substr(dot + 1);
}

std::string shell_int(std::size_t value)
{
    return std::to_string(value);
}

bool safe_scope(std::string const& scope)
{
    return scope == "system" || scope == "user";
}

std::string systemctl_prefix(std::string const& scope)
{
    return scope == "user" ? "systemctl --user" : "systemctl";
}

std::string journalctl_unit_flag(std::string const& scope, UnitName const& name)
{
    return scope == "user" ? "--user-unit=" + name : "--unit=" + name;
}

std::vector<ServiceUnit> parse_list_units(std::vector<std::string> const& lines, std::string const& scope)
{
    std::vector<ServiceUnit> units;
    for (auto const& line : lines)
    {
        std::istringstream stream(line);
        ServiceUnit unit;
        unit.scope = scope;
        stream >> unit.name >> unit.load_state >> unit.active_state >> unit.sub_state;
        std::string description;
        std::getline(stream, description);
        unit.description = linux_helpers::trim(description);
        unit.kind = unit_kind(unit.name);
        if (!unit.name.empty())
        {
            units.push_back(std::move(unit));
        }
    }
    return units;
}

std::map<std::string, std::string> parse_show_properties(std::vector<std::string> const& lines)
{
    std::map<std::string, std::string> properties;
    for (auto const& line : lines)
    {
        auto const equals = line.find('=');
        if (equals == std::string::npos)
        {
            continue;
        }
        properties.emplace(line.substr(0, equals), line.substr(equals + 1));
    }
    return properties;
}

std::string property_or_empty(std::map<std::string, std::string> const& properties, std::string const& key)
{
    if (auto const it = properties.find(key); it != properties.end())
    {
        return it->second;
    }
    return {};
}

std::vector<std::string> property_words(std::map<std::string, std::string> const& properties, std::string const& key)
{
    return linux_helpers::split_ws(property_or_empty(properties, key));
}

} // namespace

int run_command_with_input(std::string const& command, std::string const& input)
{
    FILE* pipe = popen(command.c_str(), "w");
    if (pipe == nullptr)
    {
        return -1;
    }
    if (!input.empty())
    {
        auto const written = std::fwrite(input.data(), 1, input.size(), pipe);
        if (written != input.size())
        {
            int const rc = pclose(pipe);
            return rc == 0 ? 1 : rc;
        }
    }
    return pclose(pipe);
}

SystemdProvider::SystemdProvider()
    : SystemdProvider([](std::string const& command) { return linux_helpers::run_command_lines(command); },
                      [](std::string const& command) { return std::system(command.c_str()); },
                      [](std::string const& command, std::string const& input) {
                          return run_command_with_input(command, input);
                      })
{}

SystemdProvider::SystemdProvider(LinesRunner lines_runner, CommandRunner command_runner)
    : lines_runner_(std::move(lines_runner))
    , command_runner_(std::move(command_runner))
    , command_input_runner_([](std::string const& command, std::string const& input) {
        return run_command_with_input(command, input);
    })
{}

SystemdProvider::SystemdProvider(LinesRunner lines_runner,
                                 CommandRunner command_runner,
                                 CommandInputRunner command_input_runner)
    : lines_runner_(std::move(lines_runner))
    , command_runner_(std::move(command_runner))
    , command_input_runner_(std::move(command_input_runner))
{}

std::vector<ServiceUnit> SystemdProvider::list_units() const
{
    std::vector<ServiceUnit> units;
    auto system_units =
            parse_list_units(lines_runner_("systemctl list-units --all --no-legend --plain --no-pager "
                                           "--type=service --type=socket --type=timer --type=mount --type=path "
                                           "--type=scope "
                                           "--type=slice 2>/dev/null"),
                             "system");
    auto user_units =
            parse_list_units(lines_runner_("systemctl --user list-units --all --no-legend --plain --no-pager "
                                           "--type=service --type=socket --type=timer --type=mount --type=path "
                                           "--type=scope "
                                           "--type=slice 2>/dev/null"),
                             "user");
    units.insert(
            units.end(), std::make_move_iterator(system_units.begin()), std::make_move_iterator(system_units.end()));
    units.insert(units.end(), std::make_move_iterator(user_units.begin()), std::make_move_iterator(user_units.end()));
    return units;
}

ServiceDetails SystemdProvider::read_details(UnitName const& name, std::string scope, std::size_t journal_lines) const
{
    ServiceDetails details;
    details.name = name;
    details.scope = scope;
    if (!safe_scope(scope))
    {
        details.status_lines.push_back("refusing unsafe systemd scope");
        return details;
    }
    if (!linux_helpers::safe_system_identifier(name))
    {
        details.status_lines.push_back("refusing unsafe unit name");
        return details;
    }

    auto const show_lines = lines_runner_(systemctl_prefix(scope) + " show --no-pager " + name +
                                          " --property=Id,Description,LoadState,ActiveState,SubState,UnitFileState,"
                                          "FragmentPath,MainPID,ExecMainStatus,MemoryCurrent,CPUUsageNSec,"
                                          "InvocationID,SourcePath,DropInPaths,"
                                          "Wants,Requires,After,Before 2>/dev/null");
    auto const properties = parse_show_properties(show_lines);
    details.description = property_or_empty(properties, "Description");
    details.load_state = property_or_empty(properties, "LoadState");
    details.active_state = property_or_empty(properties, "ActiveState");
    details.sub_state = property_or_empty(properties, "SubState");
    details.unit_file_state = property_or_empty(properties, "UnitFileState");
    details.fragment_path = property_or_empty(properties, "FragmentPath");
    details.main_pid = property_or_empty(properties, "MainPID");
    details.exec_main_status = property_or_empty(properties, "ExecMainStatus");
    details.memory_current = property_or_empty(properties, "MemoryCurrent");
    details.cpu_usage_nsec = property_or_empty(properties, "CPUUsageNSec");
    details.invocation_id = property_or_empty(properties, "InvocationID");
    details.source_path = property_or_empty(properties, "SourcePath");
    details.drop_in_paths = property_or_empty(properties, "DropInPaths");
    details.wants = property_words(properties, "Wants");
    details.requires_units = property_words(properties, "Requires");
    details.after = property_words(properties, "After");
    details.before = property_words(properties, "Before");

    details.status_lines = lines_runner_(systemctl_prefix(scope) + " status --no-pager --lines=12 " + name + " 2>&1");
    details.journal_lines = lines_runner_("journalctl --no-pager " + journalctl_unit_flag(scope, name) +
                                          " --lines=" + shell_int(journal_lines) + " --output=short-iso 2>&1");
    details.unit_file_lines = lines_runner_(systemctl_prefix(scope) + " cat " + name + " 2>&1");
    return details;
}

ActionResult SystemdProvider::start(UnitName const& name, std::string scope) const
{
    return run_systemctl("start", name, scope);
}

ActionResult SystemdProvider::stop(UnitName const& name, std::string scope) const
{
    return run_systemctl("stop", name, scope);
}

ActionResult SystemdProvider::restart(UnitName const& name, std::string scope) const
{
    return run_systemctl("restart", name, scope);
}

ActionResult SystemdProvider::reload(UnitName const& name, std::string scope) const
{
    return run_systemctl("reload", name, scope);
}

ActionResult SystemdProvider::enable(UnitName const& name, std::string scope) const
{
    return run_systemctl("enable", name, scope);
}

ActionResult SystemdProvider::disable(UnitName const& name, std::string scope) const
{
    return run_systemctl("disable", name, scope);
}

ActionResult SystemdProvider::mask(UnitName const& name, std::string scope) const
{
    return run_systemctl("mask", name, scope);
}

ActionResult SystemdProvider::unmask(UnitName const& name, std::string scope) const
{
    return run_systemctl("unmask", name, scope);
}

ActionResult SystemdProvider::preset(UnitName const& name, std::string scope) const
{
    return run_systemctl("preset", name, scope);
}

ActionResult SystemdProvider::write_override(UnitName const& name, std::string scope, std::string const& content) const
{
    if (!safe_scope(scope))
    {
        return {false, "refusing unsafe systemd scope"};
    }
    if (!linux_helpers::safe_system_identifier(name))
    {
        return {false, "refusing unsafe unit name"};
    }
    if (linux_helpers::trim(content).empty())
    {
        return {false, "override content is empty"};
    }
    if (content.size() > 64U * 1024U)
    {
        return {false, "override content is too large"};
    }

    auto const command = systemctl_prefix(scope) + " edit --stdin " + name + " >/dev/null 2>&1";
    int const edit_rc = command_input_runner_(command, content);
    if (edit_rc != 0)
    {
        return {false, "override failed for " + scope + " unit " + name};
    }

    auto const reload = run_systemctl("daemon-reload", "", scope);
    if (!reload.ok)
    {
        return {false, "override saved but daemon-reload failed for " + scope + " unit " + name};
    }
    return {true, "override saved for " + scope + " unit " + name};
}

ActionResult
SystemdProvider::run_systemctl(std::string const& verb, UnitName const& name, std::string const& scope) const
{
    if (!safe_scope(scope))
    {
        return {false, "refusing unsafe systemd scope"};
    }
    if (!name.empty() && !linux_helpers::safe_system_identifier(name))
    {
        return {false, "refusing unsafe unit name"};
    }
    auto command = systemctl_prefix(scope) + " " + verb;
    if (!name.empty())
    {
        command += " " + name;
    }
    command += " >/dev/null 2>&1";
    auto const rc = command_runner_(command);
    if (rc == 0)
    {
        return {true, verb + " succeeded for " + scope + " unit " + name};
    }
    return {false, verb + " failed for " + scope + " unit " + name};
}

} // namespace lt
