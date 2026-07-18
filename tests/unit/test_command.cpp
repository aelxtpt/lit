#include "Test.hpp"
#include "app/Command.hpp"

#include <string>
#include <vector>

namespace lt::test
{
namespace
{

std::vector<char*> argv_from(std::vector<std::string>& args)
{
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (auto& arg : args)
    {
        argv.push_back(arg.data());
    }
    return argv;
}

CommandLineOptions parse(std::vector<std::string> args)
{
    auto argv = argv_from(args);
    return parse_command_line(static_cast<int>(argv.size()), argv.data());
}

void parses_ssh_target()
{
    auto options = parse({"oitctl", "--ssh", "user@example", "--watch", "--json", "--processes", "5"});
    require(options.errors.empty(), "ssh target should parse without errors");
    require(options.ssh_target && *options.ssh_target == "user@example", "ssh target mismatch");
    require(options.watch && !options.once, "watch mode mismatch");
    require(options.json, "json flag mismatch");
    require(options.process_limit == 5, "process limit mismatch");
}

void parses_target_uri()
{
    auto options = parse({"oitctl", "--target", "ssh://root@host", "--remote-oitctl", "/usr/local/bin/oitctl"});
    require(options.errors.empty(), "target URI should parse without errors");
    require(options.ssh_target && *options.ssh_target == "root@host", "target URI mismatch");
    require(options.remote_oitctl == "/usr/local/bin/oitctl", "remote oitctl mismatch");
}

void rejects_missing_ssh_target()
{
    auto options = parse({"oitctl", "--ssh"});
    require(!options.errors.empty(), "missing ssh target should produce an error");
}

void parses_remote_process_action()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "process",
                          "set-affinity",
                          "--pid",
                          "123",
                          "--cpus",
                          "0,2,4"});

    require(options.errors.empty(), "remote process action should parse without errors");
    require(options.action.has_value(), "remote process action should be set");
    require(options.action->kind == TargetActionKind::process, "remote process action kind mismatch");
    require(options.action->process.action == TargetProcessAction::set_affinity, "remote process action mismatch");
    require(options.action->process.pid == 123, "remote process pid mismatch");
    require(options.action->process.cpus == std::vector<int>({0, 2, 4}), "remote process cpus mismatch");
}

void parses_remote_service_action()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "service",
                          "restart",
                          "--unit",
                          "ssh.service",
                          "--scope",
                          "user"});

    require(options.errors.empty(), "remote service action should parse without errors");
    require(options.action.has_value(), "remote service action should be set");
    require(options.action->kind == TargetActionKind::service, "remote service action kind mismatch");
    require(options.action->service.action == TargetServiceAction::restart, "remote service action mismatch");
    require(options.action->service.unit == "ssh.service", "remote service unit mismatch");
    require(options.action->service.scope == "user", "remote service scope mismatch");
}

void parses_remote_service_override_action()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "service-override",
                          "write",
                          "--unit",
                          "ssh.service",
                          "--scope",
                          "system",
                          "--stdin"});

    require(options.errors.empty(), "remote service override action should parse without errors");
    require(options.action.has_value(), "remote service override action should be set");
    require(options.action->kind == TargetActionKind::service_override, "remote service override kind mismatch");
    require(options.action->service_override.unit == "ssh.service", "remote service override unit mismatch");
    require(options.action->service_override.scope == "system", "remote service override scope mismatch");
    require(options.action->service_override.content_from_stdin, "remote service override stdin flag mismatch");
}

void parses_remote_startup_save_action()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "startup",
                          "save",
                          "--path",
                          "/home/alex/.config/autostart/demo.desktop",
                          "--stdin"});

    require(options.errors.empty(), "remote startup save action should parse without errors");
    require(options.action.has_value(), "remote startup save action should be set");
    require(options.action->kind == TargetActionKind::startup, "remote startup save kind mismatch");
    require(options.action->startup.action == TargetStartupAction::save, "remote startup save action mismatch");
    require(options.action->startup.path == "/home/alex/.config/autostart/demo.desktop",
            "remote startup save path mismatch");
    require(options.action->startup_content_from_stdin, "remote startup save stdin flag mismatch");
}

void parses_remote_startup_enable_action()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "startup",
                          "enable",
                          "--path",
                          "/home/alex/.config/autostart/demo.desktop"});

    require(options.errors.empty(), "remote startup enable action should parse without errors");
    require(options.action.has_value(), "remote startup enable action should be set");
    require(options.action->kind == TargetActionKind::startup, "remote startup enable kind mismatch");
    require(options.action->startup.action == TargetStartupAction::enable, "remote startup enable action mismatch");
    require(options.action->startup.path == "/home/alex/.config/autostart/demo.desktop",
            "remote startup enable path mismatch");
}

void parses_process_details_wire()
{
    auto options = parse({"oitctl", "--process-details-wire-v1", "--pid", "123"});

    require(options.errors.empty(), "process details wire should parse without errors");
    require(options.process_details_wire, "process details wire flag mismatch");
    require(options.process_details_pid == 123, "process details pid mismatch");
}

void parses_service_details_wire()
{
    auto options =
            parse({"oitctl", "--service-details-wire-v1", "--unit", "ssh.service", "--scope", "user",
                   "--journal-lines", "12"});

    require(options.errors.empty(), "service details wire should parse without errors");
    require(options.service_details_wire, "service details wire flag mismatch");
    require(options.service_details_unit == "ssh.service", "service details unit mismatch");
    require(options.service_details_scope == "user", "service details scope mismatch");
    require(options.service_details_journal_lines == 12, "service details journal lines mismatch");
}

void rejects_remote_process_action_without_pid()
{
    auto options = parse({"oitctl", "--remote-action-v1", "process", "terminate"});
    require(!options.errors.empty(), "remote process action without pid should produce an error");
}

void rejects_process_details_wire_without_pid()
{
    auto options = parse({"oitctl", "--process-details-wire-v1"});
    require(!options.errors.empty(), "process details wire without pid should produce an error");
}

void rejects_service_details_wire_without_unit()
{
    auto options = parse({"oitctl", "--service-details-wire-v1"});
    require(!options.errors.empty(), "service details wire without unit should produce an error");
}

void rejects_remote_service_override_without_stdin()
{
    auto options = parse({"oitctl", "--remote-action-v1", "service-override", "write", "--unit", "ssh.service"});
    require(!options.errors.empty(), "remote service override without stdin should produce an error");
}

void rejects_remote_startup_save_without_stdin()
{
    auto options = parse({"oitctl",
                          "--remote-action-v1",
                          "startup",
                          "save",
                          "--path",
                          "/home/alex/.config/autostart/demo.desktop"});
    require(!options.errors.empty(), "remote startup save without stdin should produce an error");
}

} // namespace

void command_tests(std::vector<Case>& cases)
{
    cases.push_back({"command parses ssh target", parses_ssh_target});
    cases.push_back({"command parses target URI", parses_target_uri});
    cases.push_back({"command rejects missing ssh target", rejects_missing_ssh_target});
    cases.push_back({"command parses remote process action", parses_remote_process_action});
    cases.push_back({"command parses remote service action", parses_remote_service_action});
    cases.push_back({"command parses remote service override action", parses_remote_service_override_action});
    cases.push_back({"command parses remote startup save action", parses_remote_startup_save_action});
    cases.push_back({"command parses remote startup enable action", parses_remote_startup_enable_action});
    cases.push_back({"command parses process details wire", parses_process_details_wire});
    cases.push_back({"command parses service details wire", parses_service_details_wire});
    cases.push_back({"command rejects remote process action without pid", rejects_remote_process_action_without_pid});
    cases.push_back({"command rejects process details wire without pid", rejects_process_details_wire_without_pid});
    cases.push_back({"command rejects service details wire without unit", rejects_service_details_wire_without_unit});
    cases.push_back({"command rejects remote service override without stdin",
                     rejects_remote_service_override_without_stdin});
    cases.push_back({"command rejects remote startup save without stdin", rejects_remote_startup_save_without_stdin});
}

} // namespace lt::test
