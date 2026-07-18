#include "gui/GuiPrivileges.hpp"

#include "core/Process.hpp"
#if defined(OIT_PLATFORM_MACOS)
    #include "platform/macos/MacApplication.hpp"
#endif

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <system_error>
#include <unistd.h>

namespace lt
{
namespace
{

#ifndef OIT_INSTALL_GUI_PATH
    #define OIT_INSTALL_GUI_PATH "/usr/bin/oit-gui"
#endif

#if defined(OIT_PLATFORM_LINUX)
void append_environment(std::vector<std::string>& argv, char const* name)
{
    char const* value = std::getenv(name);
    if (value != nullptr && value[0] != '\0')
    {
        argv.push_back(std::string(name) + "=" + value);
    }
}

bool matches_installed_gui_path(std::filesystem::path const& path)
{
    std::filesystem::path const installed(OIT_INSTALL_GUI_PATH);
    std::error_code error;
    if (std::filesystem::equivalent(path, installed, error))
    {
        return true;
    }

    return path == installed;
}
#endif

std::vector<char*> mutable_argv(std::vector<std::string>& args)
{
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& arg : args)
    {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    return argv;
}

} // namespace

GuiElevationCommand build_gui_elevation_command(std::filesystem::path const& gui_executable)
{
#if defined(OIT_PLATFORM_MACOS)
    constexpr std::string_view script = R"APPLESCRIPT(
on run argv
    set commandText to "/usr/bin/env OIT_MACOS_ELEVATED_GUI=1 " & quoted form of (item 1 of argv)
    repeat with argumentText in rest of argv
        set commandText to commandText & " " & quoted form of (contents of argumentText)
    end repeat
    do shell script commandText with administrator privileges
end run
)APPLESCRIPT";

    return {{"/usr/bin/osascript", "-e", std::string(script), "--", gui_executable.string()}};
#elif defined(OIT_PLATFORM_LINUX)
    GuiElevationCommand command{{"/usr/bin/pkexec"}};
    if (matches_installed_gui_path(gui_executable))
    {
        command.argv.push_back(gui_executable.string());
        return command;
    }

    command.argv.push_back("/usr/bin/env");
    append_environment(command.argv, "DISPLAY");
    append_environment(command.argv, "XAUTHORITY");
    append_environment(command.argv, "WAYLAND_DISPLAY");
    append_environment(command.argv, "XDG_RUNTIME_DIR");
    append_environment(command.argv, "DBUS_SESSION_BUS_ADDRESS");
    command.argv.push_back(gui_executable.string());
    return command;
#else
    (void)gui_executable;
    return {};
#endif
}

int relaunch_gui_as_administrator()
{
    if (process::has_administrator_privileges())
    {
        return 0;
    }

    auto const executable = process::executable_path();
    if (!executable)
    {
        std::fprintf(stderr, "OIT: unable to resolve the GUI executable path\n");
        return 1;
    }

    auto command = build_gui_elevation_command(*executable);
    if (command.argv.empty())
    {
        std::fprintf(stderr, "OIT: administrator relaunch is unsupported on this platform\n");
        return 1;
    }

    auto argv = mutable_argv(command.argv);
#if defined(OIT_PLATFORM_MACOS)
    pid_t const child = fork();
    if (child > 0)
    {
        return wait_for_macos_elevated_gui(child);
    }
    if (child == 0)
    {
        execv(command.argv.front().c_str(), argv.data());
        _exit(127);
    }
#else
    execv(command.argv.front().c_str(), argv.data());
#endif
    std::fprintf(stderr,
                 "OIT: administrator relaunch failed: %s\n",
                 std::strerror(errno));
    return 1;
}

} // namespace lt
