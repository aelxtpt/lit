#include "target/SshTargetBackend.hpp"

#include "model/ProcessDetailsWire.hpp"
#include "model/ServiceDetailsWire.hpp"
#include "model/SnapshotWire.hpp"
#include "target/TargetActionProtocol.hpp"

#include <cctype>
#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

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

std::string first_output_line(std::string const& output)
{
    auto const end = output.find('\n');
    if (end == std::string::npos)
    {
        return output;
    }
    return output.substr(0, end);
}

void close_fd(int& fd)
{
    if (fd >= 0)
    {
        close(fd);
        fd = -1;
    }
}

std::string write_all(int fd, std::string const& input)
{
    std::size_t written = 0;
    while (written < input.size())
    {
        auto const bytes = write(fd, input.data() + written, input.size() - written);
        if (bytes > 0)
        {
            written += static_cast<std::size_t>(bytes);
            continue;
        }

        if (bytes == -1 && errno == EINTR)
        {
            continue;
        }

        if (bytes == -1 && errno == EPIPE)
        {
            return {};
        }

        return "failed to write ssh stdin: " + std::string(std::strerror(errno));
    }

    return {};
}

SshCommandResult run_ssh_capture(SshCommandRequest const& request)
{
    int output_fds[2] = {-1, -1};
    if (pipe(output_fds) != 0)
    {
        return {127, "failed to create ssh pipe: " + std::string(std::strerror(errno))};
    }

    int input_fds[2] = {-1, -1};
    if (request.pipe_stdin && pipe(input_fds) != 0)
    {
        close_fd(output_fds[0]);
        close_fd(output_fds[1]);
        return {127, "failed to create ssh stdin pipe: " + std::string(std::strerror(errno))};
    }

    pid_t const child = fork();
    if (child == -1)
    {
        auto const message = "failed to fork ssh: " + std::string(std::strerror(errno));
        close_fd(output_fds[0]);
        close_fd(output_fds[1]);
        close_fd(input_fds[0]);
        close_fd(input_fds[1]);
        return {127, message};
    }

    if (child == 0)
    {
        close_fd(output_fds[0]);
        dup2(output_fds[1], STDOUT_FILENO);
        dup2(output_fds[1], STDERR_FILENO);
        close_fd(output_fds[1]);

        if (request.pipe_stdin)
        {
            close_fd(input_fds[1]);
            dup2(input_fds[0], STDIN_FILENO);
            close_fd(input_fds[0]);
        }

        std::vector<char*> argv;
        argv.reserve(request.argv.size() + 1);
        for (auto const& arg : request.argv)
        {
            argv.push_back(const_cast<char*>(arg.c_str()));
        }
        argv.push_back(nullptr);
        execvp(argv.front(), argv.data());
        _exit(127);
    }

    close_fd(output_fds[1]);
    if (request.pipe_stdin)
    {
        close_fd(input_fds[0]);
    }

    std::string output;
    if (request.pipe_stdin)
    {
        auto const write_error = write_all(input_fds[1], request.input);
        close_fd(input_fds[1]);
        if (!write_error.empty())
        {
            output += write_error + "\n";
        }
    }

    char buffer[4096];
    while (true)
    {
        ssize_t const bytes = read(output_fds[0], buffer, sizeof(buffer));
        if (bytes > 0)
        {
            output.append(buffer, static_cast<std::size_t>(bytes));
            continue;
        }
        if (bytes == 0)
        {
            break;
        }
        if (errno == EINTR)
        {
            continue;
        }

        output += "failed to read ssh output: " + std::string(std::strerror(errno));
        break;
    }
    close_fd(output_fds[0]);

    int status = 0;
    while (waitpid(child, &status, 0) < 0)
    {
        if (errno == EINTR)
        {
            continue;
        }
        return {127, "failed to wait for ssh: " + std::string(std::strerror(errno))};
    }

    return {wait_status_to_exit_code(status), std::move(output)};
}

SshCommandRunner default_runner()
{
    return [](SshCommandRequest const& request) { return run_ssh_capture(request); };
}

bool is_remote_shell_safe(char c)
{
    auto const value = static_cast<unsigned char>(c);
    return std::isalnum(value) != 0 || c == '/' || c == '.' || c == '_' || c == '-' || c == ':' || c == '@' ||
           c == '%' || c == '+' || c == ',' || c == '=' || c == '~';
}

std::string quote_remote_arg(std::string const& value)
{
    if (!value.empty())
    {
        bool safe = true;
        for (char const c : value)
        {
            safe = safe && is_remote_shell_safe(c);
        }
        if (safe)
        {
            return value;
        }
    }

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

std::vector<std::string> quote_remote_argv(std::vector<std::string> const& remote_argv)
{
    std::vector<std::string> quoted;
    quoted.reserve(remote_argv.size());
    for (auto const& arg : remote_argv)
    {
        quoted.push_back(quote_remote_arg(arg));
    }
    return quoted;
}

std::vector<std::string> ssh_argv(std::string const& ssh_target, std::vector<std::string> const& remote_argv)
{
    std::vector<std::string> argv = {"ssh", ssh_target};
    auto quoted = quote_remote_argv(remote_argv);
    argv.insert(argv.end(), quoted.begin(), quoted.end());
    return argv;
}

} // namespace

std::vector<std::string> build_ssh_snapshot_argv(std::string const& ssh_target,
                                                 std::string const& remote_oitctl,
                                                 SampleOptions const& options)
{
    std::vector<std::string> remote_args = {remote_oitctl, "--once", "--snapshot-wire-v1", "--processes", "0"};
    if (!options.collect_services)
    {
        remote_args.push_back("--no-services");
    }
    if (!options.collect_startup)
    {
        remote_args.push_back("--no-startup");
    }
    if (!options.collect_connections)
    {
        remote_args.push_back("--no-connections");
    }
    return ssh_argv(ssh_target, remote_args);
}

std::vector<std::string>
build_ssh_process_details_argv(std::string const& ssh_target,
                               std::string const& remote_oitctl,
                               Pid pid)
{
    return ssh_argv(ssh_target,
                    {remote_oitctl, std::string(process_details_wire_flag), "--pid", std::to_string(pid)});
}

std::vector<std::string>
build_ssh_service_details_argv(std::string const& ssh_target,
                               std::string const& remote_oitctl,
                               UnitName const& name,
                               std::string const& scope,
                               std::size_t journal_lines)
{
    return ssh_argv(ssh_target,
                    {remote_oitctl,
                     std::string(service_details_wire_flag),
                     "--unit",
                     name,
                     "--scope",
                     scope,
                     "--journal-lines",
                     std::to_string(journal_lines)});
}

SshTargetBackend::SshTargetBackend(std::string ssh_target, std::string remote_oitctl, SshCommandRunner runner)
    : ssh_target_(std::move(ssh_target))
    , remote_oitctl_(std::move(remote_oitctl))
    , runner_(std::move(runner))
{
    if (!runner_)
    {
        runner_ = default_runner();
    }
}

TargetIdentity SshTargetBackend::identity() const
{
    return TargetIdentity{TargetOs::Linux, "Remote Linux", "", ssh_target_, false};
}

TargetCapabilities SshTargetBackend::capabilities() const
{
    TargetCapabilities capabilities;
    capabilities.processes = true;
    capabilities.process_details = true;
    capabilities.process_signals = true;
    capabilities.process_tree_signals = true;
    capabilities.process_group_signals = true;
    capabilities.process_priority = true;
    capabilities.process_cpu_affinity = true;
    capabilities.process_cgroup_freeze = true;
    capabilities.performance = true;
    capabilities.disks = true;
    capabilities.disk_actions = true;
    capabilities.services = true;
    capabilities.service_actions = true;
    capabilities.service_overrides = true;
    capabilities.startup_entries = true;
    capabilities.startup_actions = true;
    capabilities.connections = true;
    capabilities.bpf_events = true;
    capabilities.sensors = true;
    capabilities.gpus = true;
    return capabilities;
}

SystemSnapshot SshTargetBackend::sample(SampleOptions const& options)
{
    return sample_remote(options);
}

ProcessDetails SshTargetBackend::read_process_details(Pid pid) const
{
    try
    {
        return read_process_details_remote(pid);
    }
    catch (std::runtime_error const&)
    {
        return read_process_details_from_snapshot(pid);
    }
}

ProcessDetails SshTargetBackend::read_process_details_from_snapshot(Pid pid) const
{
    SampleOptions options;
    options.collect_services = false;
    options.collect_startup = false;
    options.collect_connections = true;
    auto const snapshot = sample_remote(options);

    ProcessDetails details;
    details.info.pid = pid;
    for (auto const& row : snapshot.processes)
    {
        if (row.info.pid == pid)
        {
            details.info = row.info;
            details.credentials.real_uid = row.info.uid;
            details.credentials.effective_uid = row.info.uid;
            details.credentials.saved_uid = row.info.uid;
            details.credentials.fs_uid = row.info.uid;
            details.credentials.real_gid = row.info.gid;
            details.credentials.effective_gid = row.info.gid;
            details.credentials.saved_gid = row.info.gid;
            details.credentials.fs_gid = row.info.gid;
            break;
        }
    }

    for (auto const& row : snapshot.processes)
    {
        if (row.info.pid == details.info.ppid)
        {
            details.parent = row.info;
        }
        if (row.info.ppid == pid)
        {
            details.children.push_back(row.info);
        }
    }

    for (auto const& socket : snapshot.connections)
    {
        if (socket.pid && *socket.pid == pid)
        {
            details.sockets.push_back(socket);
        }
    }

    return details;
}

ActionResult SshTargetBackend::run_process_action(TargetProcessActionRequest const& request) const
{
    return run_remote_action(ssh_argv(ssh_target_, build_remote_process_action_argv(remote_oitctl_, request)));
}

ServiceDetails
SshTargetBackend::read_service_details(UnitName const& name, std::string scope, std::size_t journal_lines) const
{
    try
    {
        return read_service_details_remote(name, scope, journal_lines);
    }
    catch (std::runtime_error const&)
    {
        return read_service_details_from_snapshot(name, std::move(scope));
    }
}

ServiceDetails
SshTargetBackend::read_service_details_from_snapshot(UnitName const& name, std::string scope) const
{
    SampleOptions options;
    options.collect_services = true;
    options.collect_startup = false;
    options.collect_connections = false;
    auto const snapshot = sample_remote(options);

    ServiceDetails details;
    details.name = name;
    details.scope = std::move(scope);
    details.description = name;
    for (auto const& service : snapshot.services)
    {
        if (service.name != details.name || service.scope != details.scope)
        {
            continue;
        }

        details.description = service.description.empty() ? service.name : service.description;
        details.load_state = service.load_state;
        details.active_state = service.active_state;
        details.sub_state = service.sub_state;
        details.unit_file_state = service.kind;
        details.status_lines.push_back("Remote snapshot service details from " + service.scope + " unit " +
                                       service.name);
        return details;
    }

    details.status_lines.push_back("Remote service not found in latest snapshot for " + details.scope + " unit " +
                                   details.name);
    return details;
}

ActionResult SshTargetBackend::run_service_action(TargetServiceActionRequest const& request) const
{
    return run_remote_action(ssh_argv(ssh_target_, build_remote_service_action_argv(remote_oitctl_, request)));
}

ActionResult
SshTargetBackend::write_service_override(UnitName const& name, std::string scope, std::string const& content) const
{
    auto const argv = ssh_argv(ssh_target_, build_remote_service_override_argv(remote_oitctl_, name, scope));
    return run_remote_action(argv, content, true);
}

ActionResult SshTargetBackend::run_startup_action(TargetStartupActionRequest const& request) const
{
    auto const argv = ssh_argv(ssh_target_, build_remote_startup_action_argv(remote_oitctl_, request));
    if (request.action == TargetStartupAction::save)
    {
        return run_remote_action(argv, request.content, true);
    }

    return run_remote_action(argv);
}

ActionResult SshTargetBackend::run_disk_action(TargetDiskAction action) const
{
    return run_remote_action(ssh_argv(ssh_target_, build_remote_disk_action_argv(remote_oitctl_, action)));
}

SystemSnapshot SshTargetBackend::sample_remote(SampleOptions const& options) const
{
    auto const argv = build_ssh_snapshot_argv(ssh_target_, remote_oitctl_, options);
    SshCommandRequest request;
    request.argv = argv;
    auto const result = runner_(request);
    if (result.exit_code != 0)
    {
        throw std::runtime_error("remote OIT snapshot failed for ssh://" + ssh_target_ + " (exit " +
                                 std::to_string(result.exit_code) + "): " + first_output_line(result.output));
    }

    std::string error;
    auto snapshot = parse_snapshot_wire(result.output, error);
    if (!snapshot)
    {
        throw std::runtime_error("remote OIT snapshot parse failed for ssh://" + ssh_target_ + ": " + error);
    }

    return *snapshot;
}

ProcessDetails SshTargetBackend::read_process_details_remote(Pid pid) const
{
    SshCommandRequest request;
    request.argv = build_ssh_process_details_argv(ssh_target_, remote_oitctl_, pid);
    auto const result = runner_(request);
    if (result.exit_code != 0)
    {
        throw std::runtime_error("remote OIT process details failed for ssh://" + ssh_target_ + " (exit " +
                                 std::to_string(result.exit_code) + "): " + first_output_line(result.output));
    }

    std::string error;
    auto details = parse_process_details_wire(result.output, error);
    if (!details)
    {
        throw std::runtime_error("remote OIT process details parse failed for ssh://" + ssh_target_ + ": " +
                                 error);
    }

    return *details;
}

ServiceDetails
SshTargetBackend::read_service_details_remote(UnitName const& name, std::string scope, std::size_t journal_lines) const
{
    SshCommandRequest request;
    request.argv = build_ssh_service_details_argv(ssh_target_, remote_oitctl_, name, scope, journal_lines);
    auto const result = runner_(request);
    if (result.exit_code != 0)
    {
        throw std::runtime_error("remote OIT service details failed for ssh://" + ssh_target_ + " (exit " +
                                 std::to_string(result.exit_code) + "): " + first_output_line(result.output));
    }

    std::string error;
    auto details = parse_service_details_wire(result.output, error);
    if (!details)
    {
        throw std::runtime_error("remote OIT service details parse failed for ssh://" + ssh_target_ + ": " +
                                 error);
    }

    return *details;
}

ActionResult SshTargetBackend::run_remote_action(std::vector<std::string> const& remote_argv,
                                                 std::string input,
                                                 bool pipe_stdin) const
{
    auto const result = runner_(SshCommandRequest{remote_argv, std::move(input), pipe_stdin});
    auto message = first_output_line(result.output);
    if (message.empty())
    {
        message = result.exit_code == 0 ? "remote action completed" : "remote action failed";
    }

    if (result.exit_code == 0)
    {
        return {true, "remote ssh://" + ssh_target_ + ": " + message};
    }

    return {false,
            "remote action failed for ssh://" + ssh_target_ + " (exit " + std::to_string(result.exit_code) +
                    "): " + message};
}

} // namespace lt
