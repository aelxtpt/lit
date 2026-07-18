#include "Test.hpp"
#include "app/Command.hpp"
#include "app/RemoteRunner.hpp"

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

void builds_remote_argv()
{
    auto options = parse({"oitctl", "--ssh", "host", "--watch", "--json", "--processes", "0", "--refresh-ms", "1500",
                          "--no-services", "--no-startup", "--no-connections"});
    auto argv = build_remote_oitctl_argv(options);
    std::vector<std::string> const expected = {"ssh",
                                               "host",
                                               "oitctl",
                                               "--watch",
                                               "--json",
                                               "--processes",
                                               "0",
                                               "--refresh-ms",
                                               "1500",
                                               "--no-services",
                                               "--no-startup",
                                               "--no-connections"};
    require(argv == expected, "remote argv mismatch");
}

void builds_remote_wire_argv()
{
    auto options = parse({"oitctl", "--ssh", "host", "--snapshot-wire-v1", "--processes", "0"});
    auto argv = build_remote_oitctl_argv(options);
    std::vector<std::string> const expected = {
            "ssh", "host", "oitctl", "--once", "--snapshot-wire-v1", "--processes", "0"};
    require(argv == expected, "remote wire argv mismatch");
}

} // namespace

void command_tests(std::vector<Case>& cases)
{
    cases.push_back({"command parses ssh target", parses_ssh_target});
    cases.push_back({"command parses target URI", parses_target_uri});
    cases.push_back({"command rejects missing ssh target", rejects_missing_ssh_target});
    cases.push_back({"command builds remote argv", builds_remote_argv});
    cases.push_back({"command builds remote wire argv", builds_remote_wire_argv});
}

} // namespace lt::test
