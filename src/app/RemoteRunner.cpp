#include "app/RemoteRunner.hpp"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>

namespace lt
{
namespace
{

int wait_status_to_exit_code(int status)
{
    if (WIFEXITED(status))
    {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status))
    {
        return 128 + WTERMSIG(status);
    }
    return 1;
}

int run_argv(std::vector<std::string> const& args)
{
    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto const& arg : args)
    {
        argv.push_back(const_cast<char*>(arg.c_str()));
    }
    argv.push_back(nullptr);

    pid_t const child = fork();
    if (child == -1)
    {
        std::cerr << "error: failed to fork ssh: " << std::strerror(errno) << "\n";
        return 1;
    }
    if (child == 0)
    {
        execvp(argv.front(), argv.data());
        std::cerr << "error: failed to execute ssh: " << std::strerror(errno) << "\n";
        _exit(127);
    }

    int status = 0;
    while (waitpid(child, &status, 0) == -1)
    {
        if (errno != EINTR)
        {
            std::cerr << "error: failed to wait for ssh: " << std::strerror(errno) << "\n";
            return 1;
        }
    }
    return wait_status_to_exit_code(status);
}

} // namespace

std::vector<std::string> build_remote_oitctl_argv(CommandLineOptions const& options)
{
    std::vector<std::string> args;
    if (!options.ssh_target)
    {
        return args;
    }

    args.push_back("ssh");
    args.push_back(*options.ssh_target);
    args.push_back(options.remote_oitctl);
    args.push_back(options.watch ? "--watch" : "--once");
    if (options.json)
    {
        args.push_back("--json");
    }
    if (options.snapshot_wire)
    {
        args.push_back("--snapshot-wire-v1");
    }
    args.push_back("--processes");
    args.push_back(std::to_string(options.process_limit));
    if (options.watch)
    {
        args.push_back("--refresh-ms");
        args.push_back(std::to_string(options.refresh_ms));
    }
    if (!options.include_services)
    {
        args.push_back("--no-services");
    }
    if (!options.include_startup)
    {
        args.push_back("--no-startup");
    }
    if (!options.include_connections)
    {
        args.push_back("--no-connections");
    }
    return args;
}

int run_remote_oitctl(CommandLineOptions const& options)
{
    auto const args = build_remote_oitctl_argv(options);
    if (args.empty())
    {
        std::cerr << "error: no remote SSH target configured\n";
        return 2;
    }
    return run_argv(args);
}

} // namespace lt
