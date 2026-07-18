#include "Test.hpp"
#include "gui/GuiTarget.hpp"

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

GuiTargetConfig parse(std::vector<std::string> args)
{
    auto argv = argv_from(args);
    return parse_gui_target_args(static_cast<int>(argv.size()), argv.data());
}

void parses_ssh_target()
{
    auto const config = parse({"oit-gui", "--ssh", "user@host", "--remote-oitctl", "/opt/oit/oitctl"});
    require(config.errors.empty(), "gui ssh target should parse without errors");
    require(config.ssh_target && *config.ssh_target == "user@host", "gui ssh target mismatch");
    require(config.remote_oitctl == "/opt/oit/oitctl", "gui remote oitctl mismatch");
    require(gui_target_label(config) == "ssh://user@host", "gui ssh target label mismatch");
}

void parses_target_uri()
{
    auto const config = parse({"oit-gui", "--target", "ssh://root@host"});
    require(config.errors.empty(), "gui target URI should parse without errors");
    require(config.ssh_target && *config.ssh_target == "root@host", "gui target URI mismatch");
}

void rejects_unknown_arguments()
{
    auto const config = parse({"oit-gui", "--bogus"});
    require(!config.errors.empty(), "gui target parser should reject unknown arguments");
}

} // namespace

void gui_target_tests(std::vector<Case>& cases)
{
    cases.push_back({"gui target parses ssh target", parses_ssh_target});
    cases.push_back({"gui target parses target URI", parses_target_uri});
    cases.push_back({"gui target rejects unknown arguments", rejects_unknown_arguments});
}

} // namespace lt::test
