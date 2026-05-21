#include "platform/linux/Actions.hpp"

#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Procfs.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sched.h>
#include <signal.h>
#include <sstream>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace lt
{

namespace
{

bool needs_privileged_retry(int error)
{
    return error == EPERM || error == EACCES;
}

std::string pid_label(Pid pid)
{
    return "PID " + std::to_string(pid);
}

std::string signal_option(int signal)
{
    switch (signal)
    {
        case SIGTERM:
            return "-TERM";
        case SIGKILL:
            return "-KILL";
        case SIGSTOP:
            return "-STOP";
        case SIGCONT:
            return "-CONT";
        default:
            return "-" + std::to_string(signal);
    }
}

ActionResult command_result(int rc, std::string const& success, std::string const& failure)
{
    if (rc == 0)
    {
        return {true, success};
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
            return {false,
                    failure + ": authorization failed, was cancelled, or "
                              "pkexec is unavailable"};
        }
        return {false, failure + " (exit " + std::to_string(code) + ")"};
    }
    if (WIFSIGNALED(rc))
    {
        return {false, failure + " (signal " + std::to_string(WTERMSIG(rc)) + ")"};
    }
    return {false, failure};
}

ActionResult run_privileged_signal(Pid pid, int signal, char const* name)
{
    auto const command =
            "/usr/bin/pkexec /usr/bin/kill " + signal_option(signal) + " " + std::to_string(pid) + " >/dev/null 2>&1";
    return command_result(std::system(command.c_str()),
                          std::string(name) + " sent to " + pid_label(pid) + " with pkexec",
                          std::string(name) + " failed for " + pid_label(pid));
}

ActionResult run_privileged_group_signal(pid_t pgid, int signal, char const* name)
{
    auto const command = "/usr/bin/pkexec /usr/bin/kill " + signal_option(signal) + " -- -" + std::to_string(pgid) +
                         " >/dev/null 2>&1";
    return command_result(std::system(command.c_str()),
                          std::string(name) + " sent to process group " + std::to_string(pgid) + " with pkexec",
                          std::string(name) + " failed for process group " + std::to_string(pgid));
}

ActionResult run_privileged_priority(Pid pid, int nice)
{
    auto const command = "/usr/bin/pkexec /usr/bin/renice -n " + std::to_string(nice) + " -p " + std::to_string(pid) +
                         " >/dev/null 2>&1";
    return command_result(std::system(command.c_str()),
                          "priority updated for " + pid_label(pid) + " with pkexec",
                          "priority update failed for " + pid_label(pid));
}

std::string cpu_list_argument(std::vector<int> const& cpus)
{
    std::ostringstream out;
    bool first = true;
    for (auto const cpu : cpus)
    {
        if (cpu < 0 || cpu >= CPU_SETSIZE)
        {
            continue;
        }
        if (!first)
        {
            out << ',';
        }
        first = false;
        out << cpu;
    }
    return out.str();
}

ActionResult run_privileged_affinity(Pid pid, std::vector<int> const& cpus)
{
    auto const cpu_list = cpu_list_argument(cpus);
    if (cpu_list.empty())
    {
        return {false, "select at least one valid CPU"};
    }
    auto const command =
            "/usr/bin/pkexec /usr/bin/taskset -pc " + cpu_list + " " + std::to_string(pid) + " >/dev/null 2>&1";
    return command_result(std::system(command.c_str()),
                          "affinity updated for " + pid_label(pid) + " with pkexec",
                          "affinity update failed for " + pid_label(pid));
}

std::string shell_quote(std::string const& value)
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

std::optional<std::filesystem::path> cgroup_freeze_file(Pid pid)
{
    auto const lines = linux_helpers::read_lines(std::filesystem::path("/proc") / std::to_string(pid) / "cgroup");
    for (auto const& line : lines)
    {
        if (!line.starts_with("0::"))
        {
            continue;
        }
        std::filesystem::path cgroup_path = line.substr(3);
        if (cgroup_path.empty() || !cgroup_path.is_absolute())
        {
            return std::nullopt;
        }
        for (auto const& part : cgroup_path)
        {
            if (part == "..")
            {
                return std::nullopt;
            }
        }
        return std::filesystem::path("/sys/fs/cgroup") / cgroup_path.relative_path() / "cgroup.freeze";
    }
    return std::nullopt;
}

ActionResult run_privileged_cgroup_freeze(std::filesystem::path const& path, bool frozen, Pid pid)
{
    std::string const value = frozen ? "1\n" : "0\n";
    auto const inner = "printf " + shell_quote(value) + " > " + shell_quote(path.string());
    auto const command = "/usr/bin/pkexec /usr/bin/sh -c " + shell_quote(inner) + " >/dev/null 2>&1";
    return command_result(std::system(command.c_str()),
                          std::string(frozen ? "frozen " : "thawed ") + "cgroup for " + pid_label(pid) + " with pkexec",
                          std::string(frozen ? "freeze" : "thaw") + " failed for cgroup of " + pid_label(pid));
}

std::vector<Pid> collect_tree_targets(Pid root)
{
    ProcfsProvider procfs;
    auto const processes = procfs.list_processes();
    std::map<Pid, std::vector<Pid>> children;
    bool root_seen = false;
    for (auto const& process : processes)
    {
        if (process.pid == root)
        {
            root_seen = true;
        }
        if (process.ppid > 0 && process.pid != process.ppid)
        {
            children[process.ppid].push_back(process.pid);
        }
    }

    std::vector<Pid> targets;
    std::function<void(Pid)> visit = [&](Pid pid) {
        auto it = children.find(pid);
        if (it != children.end())
        {
            std::sort(it->second.begin(), it->second.end());
            for (auto const child : it->second)
            {
                visit(child);
            }
        }
        targets.push_back(pid);
    };
    if (root_seen)
    {
        visit(root);
    }
    else
    {
        targets.push_back(root);
    }
    return targets;
}

} // namespace

ActionResult ProcessController::terminate(Pid pid) const
{
    return send_signal(pid, SIGTERM, "SIGTERM");
}

ActionResult ProcessController::kill(Pid pid) const
{
    return send_signal(pid, SIGKILL, "SIGKILL");
}

ActionResult ProcessController::terminate_tree(Pid pid) const
{
    return send_tree_signal(pid, SIGTERM, "SIGTERM");
}

ActionResult ProcessController::kill_tree(Pid pid) const
{
    return send_tree_signal(pid, SIGKILL, "SIGKILL");
}

ActionResult ProcessController::terminate_group(Pid pid) const
{
    return send_group_signal(pid, SIGTERM, "SIGTERM");
}

ActionResult ProcessController::kill_group(Pid pid) const
{
    return send_group_signal(pid, SIGKILL, "SIGKILL");
}

ActionResult ProcessController::stop(Pid pid) const
{
    return send_signal(pid, SIGSTOP, "SIGSTOP");
}

ActionResult ProcessController::resume(Pid pid) const
{
    return send_signal(pid, SIGCONT, "SIGCONT");
}

ActionResult ProcessController::freeze_cgroup(Pid pid) const
{
    return set_cgroup_frozen(pid, true);
}

ActionResult ProcessController::thaw_cgroup(Pid pid) const
{
    return set_cgroup_frozen(pid, false);
}

ActionResult ProcessController::set_priority(Pid pid, int nice) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }
    if (nice < -20 || nice > 19)
    {
        return {false, "nice must be between -20 and 19"};
    }
    errno = 0;
    if (setpriority(PRIO_PROCESS, static_cast<id_t>(pid), nice) == 0)
    {
        return {true, "priority updated for " + pid_label(pid)};
    }
    int const error = errno;
    if (needs_privileged_retry(error))
    {
        return run_privileged_priority(pid, nice);
    }
    return {false, "priority update failed for " + pid_label(pid) + ": " + std::strerror(error)};
}

ActionResult ProcessController::set_affinity(Pid pid, std::vector<int> const& cpus) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }
    cpu_set_t set;
    CPU_ZERO(&set);
    bool has_cpu = false;
    for (auto const cpu : cpus)
    {
        if (cpu >= 0 && cpu < CPU_SETSIZE)
        {
            CPU_SET(cpu, &set);
            has_cpu = true;
        }
    }
    if (!has_cpu)
    {
        return {false, "select at least one valid CPU"};
    }
    errno = 0;
    if (sched_setaffinity(pid, sizeof(set), &set) == 0)
    {
        return {true, "affinity updated for " + pid_label(pid)};
    }
    int const error = errno;
    if (needs_privileged_retry(error))
    {
        return run_privileged_affinity(pid, cpus);
    }
    return {false, "affinity update failed for " + pid_label(pid) + ": " + std::strerror(error)};
}

ActionResult ProcessController::send_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }
    errno = 0;
    if (::kill(pid, signal) == 0)
    {
        return {true, std::string(name) + " sent to " + pid_label(pid)};
    }
    int const error = errno;
    if (needs_privileged_retry(error))
    {
        return run_privileged_signal(pid, signal, name);
    }
    return {false, std::string(name) + " failed for " + pid_label(pid) + ": " + std::strerror(error)};
}

ActionResult ProcessController::send_tree_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 1)
    {
        return {false, "invalid PID"};
    }

    auto const targets = collect_tree_targets(pid);
    std::vector<std::string> errors;
    for (auto const target : targets)
    {
        auto const result = send_signal(target, signal, name);
        if (!result.ok)
        {
            errors.push_back(result.message);
        }
    }

    if (errors.empty())
    {
        return {true,
                std::string(name) + " sent to process tree rooted at " + pid_label(pid) + " (" +
                        std::to_string(targets.size()) + " processes)"};
    }
    return {false, std::string(name) + " partially failed for process tree " + pid_label(pid) + ": " + errors.front()};
}

ActionResult ProcessController::send_group_signal(Pid pid, int signal, char const* name) const
{
    if (pid <= 1)
    {
        return {false, "invalid PID"};
    }
    errno = 0;
    pid_t const pgid = getpgid(pid);
    if (pgid <= 1)
    {
        int const error = errno;
        std::string message = "process group lookup failed for " + pid_label(pid);
        if (error != 0)
        {
            message += ": ";
            message += std::strerror(error);
        }
        return {false, message};
    }

    errno = 0;
    if (::kill(-pgid, signal) == 0)
    {
        return {true, std::string(name) + " sent to process group " + std::to_string(pgid)};
    }
    int const error = errno;
    if (needs_privileged_retry(error))
    {
        return run_privileged_group_signal(pgid, signal, name);
    }
    return {false,
            std::string(name) + " failed for process group " + std::to_string(pgid) + ": " + std::strerror(error)};
}

ActionResult ProcessController::set_cgroup_frozen(Pid pid, bool frozen) const
{
    if (pid <= 0)
    {
        return {false, "invalid PID"};
    }
    auto const path = cgroup_freeze_file(pid);
    if (!path)
    {
        return {false, "cgroup v2 freezer not found for " + pid_label(pid)};
    }

    errno = 0;
    std::ofstream file(*path, std::ios::trunc);
    if (file)
    {
        file << (frozen ? "1\n" : "0\n");
        if (file)
        {
            return {true, std::string(frozen ? "frozen " : "thawed ") + "cgroup for " + pid_label(pid)};
        }
    }

    int const error = errno;
    if (needs_privileged_retry(error))
    {
        return run_privileged_cgroup_freeze(*path, frozen, pid);
    }
    return {false,
            std::string(frozen ? "freeze" : "thaw") + " failed for cgroup of " + pid_label(pid) + ": " +
                    (error == 0 ? "write failed" : std::strerror(error))};
}

} // namespace lt
