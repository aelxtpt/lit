#include "Test.hpp"
#include "core/Process.hpp"
#include "gui/GuiPrivileges.hpp"

#include <filesystem>
#include <unistd.h>

namespace lt::test
{
namespace
{

void reports_current_privilege_state()
{
    require(process::has_administrator_privileges() == (geteuid() == 0),
            "GUI privilege state should match the effective user ID");
}

void resolves_current_executable()
{
    auto const executable = process::executable_path();
    require(executable.has_value(), "current executable path should resolve");
    require(std::filesystem::exists(*executable), "resolved executable path should exist");
}

void builds_native_elevation_command()
{
    std::filesystem::path const executable("/Applications/OIT Test.app/Contents/MacOS/oit-gui");
    auto const command = build_gui_elevation_command(executable);
    require(!command.argv.empty(), "elevation command should be available on a supported platform");

#if defined(OIT_PLATFORM_MACOS)
    require(command.argv.front() == "/usr/bin/osascript", "macOS elevation should use osascript");
    require(command.argv.size() == 5, "macOS elevation argv size mismatch");
    require(command.argv[1] == "-e", "macOS elevation should pass an inline AppleScript");
    require(command.argv[2].find("with administrator privileges") != std::string::npos,
            "macOS elevation should request administrator privileges");
    require(command.argv[2].find("OIT_MACOS_ELEVATED_GUI=1") != std::string::npos,
            "macOS elevation should mark the privileged GUI as a Dock accessory");
    require(command.argv[2].find("quoted form") != std::string::npos,
            "macOS elevation should shell-quote the executable path");
    require(command.argv[3] == "--", "macOS elevation should terminate osascript options");
    require(command.argv.back() == executable.string(), "macOS elevation executable mismatch");
#elif defined(OIT_PLATFORM_LINUX)
    require(command.argv.front() == "/usr/bin/pkexec", "Linux elevation should use pkexec");
    require(command.argv.back() == executable.string(), "Linux elevation executable mismatch");
#endif
}

} // namespace

void gui_privilege_tests(std::vector<Case>& cases)
{
    cases.push_back({"GUI privileges report current state", reports_current_privilege_state});
    cases.push_back({"GUI privileges resolve current executable", resolves_current_executable});
    cases.push_back({"GUI privileges build native elevation command", builds_native_elevation_command});
}

} // namespace lt::test
