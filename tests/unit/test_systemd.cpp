#include "Test.hpp"
#include "platform/linux/Systemd.hpp"

#include <string>
#include <vector>

namespace lt::test
{
namespace
{

void list_units_uses_runner_and_parses_units()
{
    std::vector<std::string> commands;
    SystemdProvider provider(
            [&](std::string const& command) {
                commands.push_back(command);
                if (command.find("systemctl --user") != std::string::npos)
                {
                    return std::vector<std::string>{"user-demo.service loaded active running User Demo"};
                }
                return std::vector<std::string>{"demo.service loaded active running Demo Service",
                                                "demo.timer loaded inactive dead Demo Timer"};
            },
            [](std::string const&) { return 0; });

    auto const units = provider.list_units();
    require(commands.size() == 2, "list_units should run system and user commands");
    require(commands.front().find("systemctl list-units") != std::string::npos,
            "list_units should call systemctl list-units");
    require(commands[1].find("systemctl --user list-units") != std::string::npos,
            "list_units should call systemctl --user list-units");
    require(units.size() == 3, "expected three parsed units");
    require(units[0].name == "demo.service", "service name mismatch");
    require(units[0].scope == "system", "service scope mismatch");
    require(units[0].kind == "service", "service kind mismatch");
    require(units[0].description == "Demo Service", "service description mismatch");
    require(units[1].name == "demo.timer", "timer name mismatch");
    require(units[1].kind == "timer", "timer kind mismatch");
    require(units[2].name == "user-demo.service", "user service name mismatch");
    require(units[2].scope == "user", "user service scope mismatch");
}

void read_details_uses_runner_and_parses_properties()
{
    std::vector<std::string> commands;
    SystemdProvider provider(
            [&](std::string const& command) {
                commands.push_back(command);
                if (command.find("systemctl show") != std::string::npos)
                {
                    return std::vector<std::string>{"Description=Demo Service",
                                                    "LoadState=loaded",
                                                    "ActiveState=active",
                                                    "SubState=running",
                                                    "UnitFileState=enabled",
                                                    "FragmentPath=/usr/lib/systemd/system/demo.service",
                                                    "MainPID=123",
                                                    "ExecMainStatus=0",
                                                    "MemoryCurrent=4096",
                                                    "CPUUsageNSec=123456",
                                                    "InvocationID=abc",
                                                    "SourcePath=/etc/systemd/system/demo.service",
                                                    "DropInPaths=/etc/systemd/system/demo.service.d/override.conf "
                                                    "/run/systemd/system/demo.service.d/runtime.conf",
                                                    "Wants=network-online.target",
                                                    "Requires=basic.target sysinit.target",
                                                    "After=network.target",
                                                    "Before=multi-user.target"};
                }
                if (command.find("systemctl status") != std::string::npos)
                {
                    return std::vector<std::string>{"status line"};
                }
                if (command.find("journalctl") != std::string::npos)
                {
                    return std::vector<std::string>{"journal line"};
                }
                if (command.find("systemctl cat") != std::string::npos)
                {
                    return std::vector<std::string>{"[Service]", "ExecStart=/bin/true"};
                }
                return std::vector<std::string>{};
            },
            [](std::string const&) { return 0; });

    auto const details = provider.read_details("demo.service", "system", 25);
    require(commands.size() == 4, "read_details should run four commands");
    require(commands[0].find("systemctl show") != std::string::npos, "read_details should query systemctl show first");
    require(commands[2].find("--lines=25") != std::string::npos,
            "read_details should pass requested journal line count");
    require(details.name == "demo.service", "details name mismatch");
    require(details.scope == "system", "details scope mismatch");
    require(details.description == "Demo Service", "description mismatch");
    require(details.load_state == "loaded", "load state mismatch");
    require(details.active_state == "active", "active state mismatch");
    require(details.sub_state == "running", "sub state mismatch");
    require(details.unit_file_state == "enabled", "unit file state mismatch");
    require(details.fragment_path == "/usr/lib/systemd/system/demo.service", "fragment path mismatch");
    require(details.main_pid == "123", "main pid mismatch");
    require(details.exec_main_status == "0", "exec main status mismatch");
    require(details.memory_current == "4096", "memory current mismatch");
    require(details.cpu_usage_nsec == "123456", "cpu usage mismatch");
    require(details.invocation_id == "abc", "invocation id mismatch");
    require(details.source_path == "/etc/systemd/system/demo.service", "source path mismatch");
    require(details.drop_in_paths == "/etc/systemd/system/demo.service.d/override.conf "
                                     "/run/systemd/system/demo.service.d/runtime.conf",
            "drop-in paths mismatch");
    require(details.wants.size() == 1 && details.wants[0] == "network-online.target", "wants dependencies mismatch");
    require(details.requires_units.size() == 2 && details.requires_units[0] == "basic.target" &&
                    details.requires_units[1] == "sysinit.target",
            "requires dependencies mismatch");
    require(details.after.size() == 1 && details.after[0] == "network.target", "after dependencies mismatch");
    require(details.before.size() == 1 && details.before[0] == "multi-user.target", "before dependencies mismatch");
    require(details.status_lines.size() == 1 && details.status_lines[0] == "status line", "status lines mismatch");
    require(details.journal_lines.size() == 1 && details.journal_lines[0] == "journal line", "journal lines mismatch");
    require(details.unit_file_lines.size() == 2 && details.unit_file_lines[1] == "ExecStart=/bin/true",
            "unit file lines mismatch");
}

void unsafe_unit_names_are_rejected_before_running_commands()
{
    int line_runs = 0;
    int command_runs = 0;
    SystemdProvider provider(
            [&](std::string const&) {
                ++line_runs;
                return std::vector<std::string>{};
            },
            [&](std::string const&) {
                ++command_runs;
                return 0;
            });

    auto const details = provider.read_details("bad;unit.service");
    require(line_runs == 0, "unsafe details should not run shell commands");
    require(details.status_lines.size() == 1 && details.status_lines[0] == "refusing unsafe unit name",
            "unsafe details should explain refusal");

    auto const result = provider.start("bad;unit.service");
    require(command_runs == 0, "unsafe action should not run shell commands");
    require(!result.ok, "unsafe action should fail");
    require(result.message == "refusing unsafe unit name", "unsafe action should explain refusal");
}

void actions_run_through_command_runner()
{
    std::string captured;
    SystemdProvider provider([](std::string const&) { return std::vector<std::string>{}; },
                             [&](std::string const& command) {
                                 captured = command;
                                 return 0;
                             });

    auto const result = provider.restart("demo.service");
    require(result.ok, "restart should report success for zero exit code");
    require(result.message == "restart succeeded for system unit demo.service", "restart success message mismatch");
    require(captured == "systemctl restart demo.service >/dev/null 2>&1", "restart command mismatch");

    captured.clear();
    auto const preset = provider.preset("demo.service");
    require(preset.ok, "preset should report success for zero exit code");
    require(captured == "systemctl preset demo.service >/dev/null 2>&1", "preset command mismatch");

    captured.clear();
    auto const user_restart = provider.restart("demo.service", "user");
    require(user_restart.ok, "user restart should report success");
    require(captured == "systemctl --user restart demo.service >/dev/null 2>&1", "user restart command mismatch");
}

void action_failure_is_reported()
{
    SystemdProvider provider([](std::string const&) { return std::vector<std::string>{}; },
                             [](std::string const&) { return 1; });

    auto const result = provider.stop("demo.service");
    require(!result.ok, "non-zero command runner result should fail");
    require(result.message == "stop failed for system unit demo.service", "stop failure message mismatch");
}

void writes_override_through_stdin_and_reloads()
{
    std::vector<std::string> commands;
    std::vector<std::string> inputs;
    SystemdProvider provider([](std::string const&) { return std::vector<std::string>{}; },
                             [&](std::string const& command) {
                                 commands.push_back(command);
                                 return 0;
                             },
                             [&](std::string const& command, std::string const& input) {
                                 commands.push_back(command);
                                 inputs.push_back(input);
                                 return 0;
                             });

    auto const result = provider.write_override("demo.service", "user", "[Service]\nNice=5\n");
    require(result.ok, "override write should succeed");
    require(result.message == "override saved for user unit demo.service", "override success message mismatch");
    require(commands.size() == 2, "override should run edit and daemon-reload");
    require(commands[0] == "systemctl --user edit --stdin demo.service >/dev/null 2>&1",
            "override edit command mismatch");
    require(commands[1] == "systemctl --user daemon-reload >/dev/null 2>&1", "override daemon-reload command mismatch");
    require(inputs.size() == 1 && inputs[0] == "[Service]\nNice=5\n", "override stdin content mismatch");
}

void rejects_empty_override()
{
    int command_runs = 0;
    SystemdProvider provider([](std::string const&) { return std::vector<std::string>{}; },
                             [&](std::string const&) {
                                 ++command_runs;
                                 return 0;
                             },
                             [&](std::string const&, std::string const&) {
                                 ++command_runs;
                                 return 0;
                             });

    auto const result = provider.write_override("demo.service", "system", "  \n");
    require(!result.ok, "empty override should fail");
    require(result.message == "override content is empty", "empty override message mismatch");
    require(command_runs == 0, "empty override should not run commands");
}

} // namespace

void systemd_tests(std::vector<Case>& cases)
{
    cases.push_back({"systemd list units uses runner and parses units", list_units_uses_runner_and_parses_units});
    cases.push_back({"systemd read details parses properties", read_details_uses_runner_and_parses_properties});
    cases.push_back({"systemd rejects unsafe unit names", unsafe_unit_names_are_rejected_before_running_commands});
    cases.push_back({"systemd actions run through command runner", actions_run_through_command_runner});
    cases.push_back({"systemd action failure is reported", action_failure_is_reported});
    cases.push_back({"systemd writes override through stdin", writes_override_through_stdin_and_reloads});
    cases.push_back({"systemd rejects empty override", rejects_empty_override});
}

} // namespace lt::test
