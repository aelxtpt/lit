#include "Test.hpp"
#include "platform/macos/MacLaunchd.hpp"

#include <string>
#include <vector>

namespace lt::test
{
namespace
{

void validates_launchd_labels()
{
    require(is_safe_launchd_label("com.example.worker"), "ordinary launchd label should be accepted");
    require(is_safe_launchd_label("com-example_worker.1"), "safe launchd punctuation should be accepted");
    require(!is_safe_launchd_label(""), "empty launchd label should be rejected");
    require(!is_safe_launchd_label("bad;label"), "shell metacharacters should be rejected");
    require(!is_safe_launchd_label("../bad"), "path-like labels should be rejected");
}

void maps_launchd_domains()
{
    auto const user_domain = launchd_domain_for_scope("user");
    require(launchd_domain_for_scope("system") == "system", "system scope should map to the system launchd domain");
    require(user_domain.starts_with("gui/"), "user scope should map to the current gui launchd domain");
    require(launchd_target("system", "com.example.daemon") == "system/com.example.daemon",
            "system launchd target mismatch");
    require(launchd_target("user", "com.example.agent") == user_domain + "/com.example.agent",
            "user launchd target mismatch");
}

void parses_print_disabled_output()
{
    auto const states = parse_launchd_enabled_states({"",
                                                      "\tdisabled services = {",
                                                      "\t\t\"com.example.enabled\" => enabled",
                                                      "\t\t\"com.example.disabled\" => disabled",
                                                      "\t\tmalformed",
                                                      "\t}"});
    require(states.size() == 2, "expected two parsed launchd states");
    require(states.at("com.example.enabled"), "enabled state mismatch");
    require(!states.at("com.example.disabled"), "disabled state mismatch");
}

void applies_print_details()
{
    ServiceDetails details;
    details.name = "com.example.daemon";
    details.scope = "system";
    details.load_state = "loaded";

    apply_launchd_print_details(details,
                                {"system/com.example.daemon = {",
                                 "\tpath = /Library/LaunchDaemons/com.example.daemon.plist",
                                 "\ttype = LaunchDaemon",
                                 "\tstate = not running",
                                 "\tprogram = /Library/PrivilegedHelperTools/com.example.daemon",
                                 "\tlast exit code = 5",
                                 "}"});

    require(details.fragment_path == "/Library/LaunchDaemons/com.example.daemon.plist",
            "launchd fragment path mismatch");
    require(details.unit_file_state == "LaunchDaemon", "launchd type mismatch");
    require(details.active_state == "inactive", "launchd active state mismatch");
    require(details.sub_state == "not running", "launchd sub state mismatch");
    require(details.source_path == "/Library/PrivilegedHelperTools/com.example.daemon",
            "launchd program path mismatch");
    require(details.exec_main_status == "5", "launchd exit status mismatch");
}

void builds_service_commands()
{
    std::string error;
    auto const command = build_launchd_service_command(
            TargetServiceActionRequest{TargetServiceAction::restart, "com.example.agent", "user"}, error);
    require(command.has_value(), "restart command should be built");
    require(command->argv == std::vector<std::string>{"/bin/launchctl",
                                                       "kickstart",
                                                       "-k",
                                                       launchd_target("user", "com.example.agent")},
            "restart launchctl argv mismatch");
    require(command->success_message == "restart requested for user launchd service com.example.agent",
            "restart success message mismatch");

    auto const disable = build_launchd_service_command(
            TargetServiceActionRequest{TargetServiceAction::disable, "com.example.daemon", "system"}, error);
    require(disable.has_value(), "disable command should be built");
    require(disable->argv ==
                    std::vector<std::string>{"/bin/launchctl", "disable", "system/com.example.daemon"},
            "system disable launchctl argv mismatch");
}

void rejects_unsupported_service_semantics()
{
    std::string error;
    auto const command = build_launchd_service_command(
            TargetServiceActionRequest{TargetServiceAction::mask, "com.example.agent", "user"}, error);
    require(!command.has_value(), "mask should not produce a launchctl command");
    require(error == "macOS launchd does not support systemd mask semantics", "mask rejection message mismatch");

    auto const unsafe = build_launchd_service_command(
            TargetServiceActionRequest{TargetServiceAction::start, "bad;label", "user"}, error);
    require(!unsafe.has_value(), "unsafe labels should not produce a command");
    require(error == "refusing unsafe launchd label", "unsafe label rejection message mismatch");
}

void builds_startup_commands_from_plist_paths()
{
    std::string error;
    auto const user = build_launchd_startup_command(
            TargetStartupActionRequest{TargetStartupAction::enable,
                                       "/Users/alex/Library/LaunchAgents/com.example.agent.plist",
                                       ""},
            error);
    require(user.has_value(), "user launch agent enable command should be built");
    require(user->argv ==
                    std::vector<std::string>{"/bin/launchctl",
                                             "enable",
                                             launchd_target("user", "com.example.agent")},
            "user launch agent argv mismatch");

    auto const system = build_launchd_startup_command(
            TargetStartupActionRequest{TargetStartupAction::disable,
                                       "/Library/LaunchDaemons/com.example.daemon.plist",
                                       ""},
            error);
    require(system.has_value(), "system launch daemon disable command should be built");
    require(system->argv ==
                    std::vector<std::string>{"/bin/launchctl", "disable", "system/com.example.daemon"},
            "system launch daemon argv mismatch");
}

void rejects_unsafe_startup_paths()
{
    std::string error;
    auto const wrong_extension = build_launchd_startup_command(
            TargetStartupActionRequest{TargetStartupAction::enable, "/tmp/com.example.agent.txt", ""}, error);
    require(!wrong_extension.has_value(), "non-plist startup path should be rejected");
    require(error == "macOS startup actions require a safe launchd plist path",
            "non-plist rejection message mismatch");

    auto const save = build_launchd_startup_command(
            TargetStartupActionRequest{TargetStartupAction::save, "/Library/LaunchAgents/com.example.agent.plist", ""},
            error);
    require(!save.has_value(), "plist save should remain unsupported");
    require(error == "macOS launchd plist editing is not implemented safely yet",
            "plist save rejection message mismatch");
}

} // namespace

void mac_launchd_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac launchd validates labels", validates_launchd_labels});
    cases.push_back({"mac launchd maps domains", maps_launchd_domains});
    cases.push_back({"mac launchd parses print-disabled output", parses_print_disabled_output});
    cases.push_back({"mac launchd applies print details", applies_print_details});
    cases.push_back({"mac launchd builds service commands", builds_service_commands});
    cases.push_back({"mac launchd rejects unsupported service semantics", rejects_unsupported_service_semantics});
    cases.push_back({"mac launchd builds startup commands from plist paths", builds_startup_commands_from_plist_paths});
    cases.push_back({"mac launchd rejects unsafe startup paths", rejects_unsafe_startup_paths});
}

} // namespace lt::test
