#include "platform/linux/DiskActions.hpp"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

namespace lt
{
namespace
{

bool running_as_root()
{
    return geteuid() == 0;
}

ActionResult disk_command_result(int rc, std::string success, std::string failure)
{
    if (rc == 0)
    {
        return {true, std::move(success)};
    }
    if (rc == -1)
    {
        return {false, failure + ": " + std::strerror(errno)};
    }
    if (WIFEXITED(rc))
    {
        int const code = WEXITSTATUS(rc);
        if (code == 126 || code == 127)
        {
            return {false, failure + ": command unavailable or authorization failed"};
        }
        return {false, failure + " (exit " + std::to_string(code) + ")"};
    }
    if (WIFSIGNALED(rc))
    {
        return {false, failure + " (signal " + std::to_string(WTERMSIG(rc)) + ")"};
    }
    return {false, std::move(failure)};
}

std::string shell_quote(std::string_view value)
{
    std::string quoted = "'";
    for (char const c : value)
    {
        if (c == '\'')
        {
            quoted += "'\\''";
        }
        else
        {
            quoted += c;
        }
    }
    quoted += "'";
    return quoted;
}

ActionResult run_disk_shell(std::string command, std::string success, std::string failure)
{
    command += " >/dev/null 2>&1";
    return disk_command_result(std::system(command.c_str()), std::move(success), std::move(failure));
}

} // namespace

ActionResult run_linux_disk_action(TargetDiskAction action)
{
    switch (action)
    {
        case TargetDiskAction::sync_all:
            return run_disk_shell("/usr/bin/env sync", "filesystem sync completed", "filesystem sync failed");
        case TargetDiskAction::trim_ssds:
            if (running_as_root())
            {
                return run_disk_shell("/usr/bin/env fstrim -av", "SSD trim completed", "SSD trim failed");
            }
            return run_disk_shell(
                    "/usr/bin/pkexec /usr/bin/env fstrim -av", "SSD trim completed with pkexec", "SSD trim failed");
        case TargetDiskAction::drop_caches:
        {
            auto const inner = "sync; echo 3 > /proc/sys/vm/drop_caches";
            if (running_as_root())
            {
                return run_disk_shell(
                        "/usr/bin/sh -c " + shell_quote(inner), "filesystem caches dropped", "drop caches failed");
            }
            return run_disk_shell("/usr/bin/pkexec /usr/bin/sh -c " + shell_quote(inner),
                                  "filesystem caches dropped with pkexec",
                                  "drop caches failed");
        }
    }
    return {false, "unknown disk action"};
}

} // namespace lt
