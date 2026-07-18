#include "Test.hpp"
#include "model/ProcessDetailsWire.hpp"
#include "model/ServiceDetailsWire.hpp"
#include "model/SnapshotWire.hpp"
#include "target/SshTargetBackend.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace lt::test
{
namespace
{

SystemSnapshot remote_snapshot()
{
    SystemSnapshot snapshot;
    snapshot.performance.distro = "Ubuntu";
    snapshot.performance.kernel_release = "6.8.0";
    snapshot.performance.memory.total_bytes = 4096;

    ProcessRow process;
    process.info.pid = 100;
    process.info.name = "remote-worker";
    process.info.user = "root";
    process.info.state = "running";
    process.metrics.rss_bytes = 1024;
    snapshot.processes.push_back(std::move(process));

    snapshot.services.push_back(ServiceUnit{.name = "ssh.service",
                                            .scope = "system",
                                            .load_state = "loaded",
                                            .active_state = "active",
                                            .sub_state = "running",
                                            .description = "OpenSSH server",
                                            .kind = "service"});
    return snapshot;
}

SystemSnapshot remote_details_snapshot()
{
    auto snapshot = remote_snapshot();
    snapshot.processes[0].info.ppid = 1;
    snapshot.processes[0].info.command = "/usr/bin/remote-worker";
    snapshot.processes[0].info.uid = 42;
    snapshot.processes[0].info.gid = 43;

    ProcessRow parent;
    parent.info.pid = 1;
    parent.info.name = "systemd";
    snapshot.processes.push_back(std::move(parent));

    ProcessRow child;
    child.info.pid = 101;
    child.info.ppid = 100;
    child.info.name = "remote-child";
    snapshot.processes.push_back(std::move(child));

    SocketInfo socket;
    socket.protocol = "tcp";
    socket.local_address = "10.0.0.1";
    socket.local_port = 8080;
    socket.pid = 100;
    socket.process_name = "remote-worker";
    snapshot.connections.push_back(std::move(socket));

    return snapshot;
}

ProcessDetails remote_process_details()
{
    ProcessDetails details;
    details.info.pid = 100;
    details.info.ppid = 1;
    details.info.name = "remote-worker";
    details.info.command = "/usr/bin/remote-worker";
    details.info.user = "root";
    details.info.uid = 42;
    details.info.gid = 43;

    ProcessInfo parent;
    parent.pid = 1;
    parent.name = "systemd";
    details.parent = std::move(parent);

    ProcessInfo child;
    child.pid = 101;
    child.ppid = 100;
    child.name = "remote-child";
    details.children.push_back(std::move(child));

    details.threads.push_back(ThreadInfo{.tid = 1001, .name = "worker-thread", .state = "sleeping"});
    details.fds.push_back(FileDescriptorInfo{.fd = 4, .target = "/var/log/app.log", .kind = "vnode"});
    details.maps.push_back(MemoryMapInfo{.start = 4096,
                                         .end = 8192,
                                         .permissions = "r--p",
                                         .offset = 0,
                                         .device = "00:01",
                                         .inode = 7,
                                         .path = "/usr/bin/remote-worker"});
    details.environment["REMOTE_MODE"] = "full";
    details.credentials.real_uid = 42;
    details.credentials.effective_uid = 42;
    details.credentials.saved_uid = 42;
    details.credentials.fs_uid = 42;
    details.credentials.real_gid = 43;
    details.credentials.effective_gid = 43;
    details.credentials.saved_gid = 43;
    details.credentials.fs_gid = 43;
    details.namespaces.links["pid"] = "pid:[4026531836]";
    details.cgroup.entries.push_back("0::/system.slice/remote.service");

    SocketInfo socket;
    socket.protocol = "tcp";
    socket.local_address = "10.0.0.1";
    socket.local_port = 8080;
    socket.pid = 100;
    socket.process_name = "remote-worker";
    details.sockets.push_back(std::move(socket));

    return details;
}

ServiceDetails remote_service_details()
{
    ServiceDetails details;
    details.name = "ssh.service";
    details.scope = "system";
    details.description = "OpenSSH server";
    details.load_state = "loaded";
    details.active_state = "active";
    details.sub_state = "running";
    details.unit_file_state = "enabled";
    details.fragment_path = "/lib/systemd/system/ssh.service";
    details.main_pid = "22";
    details.exec_main_status = "0";
    details.memory_current = "1048576";
    details.cpu_usage_nsec = "123456";
    details.invocation_id = "abcd";
    details.source_path = "/lib/systemd/system/ssh.service";
    details.drop_in_paths = "/etc/systemd/system/ssh.service.d/override.conf";
    details.wants = {"network-online.target"};
    details.requires_units = {"basic.target"};
    details.after = {"network.target"};
    details.before = {"shutdown.target"};
    details.status_lines = {"Loaded: loaded", "Active: active"};
    details.journal_lines = {"2026-07-18 sshd started"};
    details.unit_file_lines = {"[Service]", "ExecStart=/usr/sbin/sshd -D"};
    return details;
}

bool contains_arg(std::vector<std::string> const& argv, std::string const& arg)
{
    return std::find(argv.begin(), argv.end(), arg) != argv.end();
}

void builds_snapshot_argv()
{
    SampleOptions options;
    options.collect_services = false;
    options.collect_startup = true;
    options.collect_connections = false;

    auto const argv = build_ssh_snapshot_argv("user@host", "/opt/oit/oitctl", options);
    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "/opt/oit/oitctl",
                                               "--once",
                                               "--snapshot-wire-v1",
                                               "--processes",
                                               "0",
                                               "--no-services",
                                               "--no-connections"};
    require(argv == expected, "ssh snapshot argv mismatch");
}

void quotes_remote_snapshot_argv()
{
    auto const argv = build_ssh_snapshot_argv("user@host", "/opt/OIT Tools/oitctl", SampleOptions{});
    require(argv.size() >= 3, "quoted ssh snapshot argv size mismatch");
    require(argv[2] == "'/opt/OIT Tools/oitctl'", "ssh snapshot remote command should be shell quoted");
}

void samples_remote_snapshot()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, snapshot_wire_text(remote_snapshot())};
    });

    SampleOptions options;
    options.collect_startup = false;
    auto const snapshot = backend.sample(options);

    require(captured.size() == 8 && captured[0] == "ssh" && captured[5] == "--processes",
            "backend should run ssh snapshot command");
    require(snapshot.performance.distro == "Ubuntu", "remote distro mismatch");
    require(snapshot.processes.size() == 1 && snapshot.processes[0].info.name == "remote-worker",
            "remote process mismatch");
    require(snapshot.services.size() == 1 && snapshot.services[0].name == "ssh.service", "remote service mismatch");
}

void advertises_remote_linux_capabilities()
{
    SshTargetBackend backend("user@host", "oitctl", [](SshCommandRequest const&) {
        return SshCommandResult{0, snapshot_wire_text(remote_snapshot())};
    });

    auto const capabilities = backend.capabilities();
    require(capabilities.process_details, "ssh target should advertise process details");
    require(capabilities.process_signals, "ssh target should advertise process signals");
    require(capabilities.process_cpu_affinity, "ssh target should advertise process affinity");
    require(capabilities.disk_actions, "ssh target should advertise disk actions");
    require(capabilities.service_actions, "ssh target should advertise service actions");
    require(capabilities.service_overrides, "ssh target should advertise service overrides");
    require(capabilities.startup_actions, "ssh target should advertise startup actions");
    require(capabilities.bpf_events, "ssh target should advertise bpf event snapshots");
    require(capabilities.sensors, "ssh target should advertise sensor snapshots");
    require(capabilities.gpus, "ssh target should advertise gpu snapshots");
}

void reads_process_details_from_remote_wire()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, process_details_wire_text(remote_process_details())};
    });

    auto const details = backend.read_process_details(100);

    std::vector<std::string> const expected = {
            "ssh", "user@host", "oitctl", "--process-details-wire-v1", "--pid", "100"};
    require(captured == expected, "remote process details argv mismatch");
    require(details.info.name == "remote-worker", "remote details process mismatch");
    require(details.parent && details.parent->name == "systemd", "remote details parent mismatch");
    require(details.children.size() == 1 && details.children[0].name == "remote-child",
            "remote details children mismatch");
    require(details.threads.size() == 1 && details.threads[0].name == "worker-thread",
            "remote details threads mismatch");
    require(details.fds.size() == 1 && details.fds[0].fd == 4, "remote details fd mismatch");
    require(details.maps.size() == 1 && details.maps[0].inode == 7, "remote details map mismatch");
    require(details.environment.at("REMOTE_MODE") == "full", "remote details environment mismatch");
    require(details.credentials.real_uid == 42 && details.credentials.real_gid == 43,
            "remote details credentials mismatch");
    require(details.namespaces.links.at("pid") == "pid:[4026531836]", "remote details namespace mismatch");
    require(details.cgroup.entries.size() == 1, "remote details cgroup mismatch");
    require(details.sockets.size() == 1 && details.sockets[0].local_port == 8080, "remote details sockets mismatch");
}

void falls_back_to_snapshot_process_details()
{
    std::vector<std::vector<std::string>> calls;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        calls.push_back(request.argv);
        if (calls.size() == 1)
        {
            return SshCommandResult{2, "unknown argument: --process-details-wire-v1\n"};
        }
        return SshCommandResult{0, snapshot_wire_text(remote_details_snapshot())};
    });

    auto const details = backend.read_process_details(100);

    require(calls.size() == 2, "remote details should fallback to snapshot after wire failure");
    require(contains_arg(calls[0], "--process-details-wire-v1"), "details should try the dedicated wire first");
    require(contains_arg(calls[1], "--no-services"), "details snapshot should skip services");
    require(contains_arg(calls[1], "--no-startup"), "details snapshot should skip startup entries");
    require(!contains_arg(calls[1], "--no-connections"), "details snapshot should collect connections");
    require(details.info.name == "remote-worker", "remote details process mismatch");
    require(details.info.command == "/usr/bin/remote-worker", "remote details command mismatch");
    require(details.parent && details.parent->name == "systemd", "remote details parent mismatch");
    require(details.children.size() == 1 && details.children[0].name == "remote-child",
            "remote details children mismatch");
    require(details.sockets.size() == 1 && details.sockets[0].local_port == 8080, "remote details sockets mismatch");
    require(details.credentials.real_uid == 42 && details.credentials.real_gid == 43,
            "remote details credentials mismatch");
}

void reads_service_details_from_remote_wire()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, service_details_wire_text(remote_service_details())};
    });

    auto const details = backend.read_service_details("ssh.service", "system", 12);

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "oitctl",
                                               "--service-details-wire-v1",
                                               "--unit",
                                               "ssh.service",
                                               "--scope",
                                               "system",
                                               "--journal-lines",
                                               "12"};
    require(captured == expected, "remote service details argv mismatch");
    require(details.name == "ssh.service", "remote service details name mismatch");
    require(details.description == "OpenSSH server", "remote service details description mismatch");
    require(details.fragment_path == "/lib/systemd/system/ssh.service", "remote service fragment mismatch");
    require(details.main_pid == "22", "remote service main pid mismatch");
    require(details.wants.size() == 1 && details.wants[0] == "network-online.target",
            "remote service wants mismatch");
    require(details.journal_lines.size() == 1 && details.journal_lines[0].find("sshd") != std::string::npos,
            "remote service journal mismatch");
    require(details.unit_file_lines.size() == 2, "remote service unit file mismatch");
}

void falls_back_to_snapshot_service_details()
{
    std::vector<std::vector<std::string>> calls;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        calls.push_back(request.argv);
        if (calls.size() == 1)
        {
            return SshCommandResult{2, "unknown argument: --service-details-wire-v1\n"};
        }
        return SshCommandResult{0, snapshot_wire_text(remote_snapshot())};
    });

    auto const details = backend.read_service_details("ssh.service", "system");

    require(calls.size() == 2, "remote service details should fallback to snapshot after wire failure");
    require(contains_arg(calls[0], "--service-details-wire-v1"), "service details should try dedicated wire first");
    require(!contains_arg(calls[1], "--no-services"), "service details snapshot should collect services");
    require(contains_arg(calls[1], "--no-startup"), "service details snapshot should skip startup entries");
    require(contains_arg(calls[1], "--no-connections"), "service details snapshot should skip connections");
    require(details.name == "ssh.service", "remote service details name mismatch");
    require(details.description == "OpenSSH server", "remote service details description mismatch");
    require(details.load_state == "loaded", "remote service details load state mismatch");
    require(details.active_state == "active", "remote service details active state mismatch");
    require(details.sub_state == "running", "remote service details sub state mismatch");
    require(details.unit_file_state == "service", "remote service details kind mismatch");
    require(!details.status_lines.empty(), "remote service details should include status context");
}

void runs_remote_process_action()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "/opt/oit/oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, "SIGTERM sent to PID 100\n"};
    });

    TargetProcessActionRequest request;
    request.action = TargetProcessAction::terminate;
    request.pid = 100;
    auto const result = backend.run_process_action(request);

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "/opt/oit/oitctl",
                                               "--remote-action-v1",
                                               "process",
                                               "terminate",
                                               "--pid",
                                               "100"};
    require(captured == expected, "remote process action argv mismatch");
    require(result.ok, "remote process action should succeed");
    require(result.message.find("SIGTERM sent") != std::string::npos, "remote process action message mismatch");
}

void runs_remote_service_action()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, "service restarted\n"};
    });

    auto const result = backend.run_service_action(
            TargetServiceActionRequest{TargetServiceAction::restart, "ssh.service", "user"});

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "oitctl",
                                               "--remote-action-v1",
                                               "service",
                                               "restart",
                                               "--unit",
                                               "ssh.service",
                                               "--scope",
                                               "user"};
    require(captured == expected, "remote service action argv mismatch");
    require(result.ok, "remote service action should succeed");
    require(result.message.find("service restarted") != std::string::npos, "remote service action message mismatch");
}

void writes_remote_service_override()
{
    std::vector<std::string> captured;
    std::string captured_input;
    bool captured_pipe_stdin = false;
    SshTargetBackend backend("user@host", "/opt/OIT Tools/oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        captured_input = request.input;
        captured_pipe_stdin = request.pipe_stdin;
        return SshCommandResult{0, "override saved for system unit ssh.service\n"};
    });

    auto const content = "[Service]\nNice=5\n";
    auto const result = backend.write_service_override("ssh.service", "system", content);

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "'/opt/OIT Tools/oitctl'",
                                               "--remote-action-v1",
                                               "service-override",
                                               "write",
                                               "--unit",
                                               "ssh.service",
                                               "--scope",
                                               "system",
                                               "--stdin"};
    require(captured == expected, "remote service override argv mismatch");
    require(captured_input == content, "remote service override stdin mismatch");
    require(captured_pipe_stdin, "remote service override should pipe stdin");
    require(result.ok, "remote service override should succeed");
    require(result.message.find("override saved") != std::string::npos, "remote service override message mismatch");
}

void runs_remote_startup_enable()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{0, "enabled /home/alex/.config/autostart/demo.desktop\n"};
    });

    TargetStartupActionRequest request;
    request.action = TargetStartupAction::enable;
    request.path = "/home/alex/.config/autostart/demo.desktop";
    auto const result = backend.run_startup_action(request);

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "oitctl",
                                               "--remote-action-v1",
                                               "startup",
                                               "enable",
                                               "--path",
                                               "/home/alex/.config/autostart/demo.desktop"};
    require(captured == expected, "remote startup enable argv mismatch");
    require(result.ok, "remote startup enable should succeed");
    require(result.message.find("enabled") != std::string::npos, "remote startup enable message mismatch");
}

void saves_remote_startup_entry()
{
    std::vector<std::string> captured;
    std::string captured_input;
    bool captured_pipe_stdin = false;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        captured_input = request.input;
        captured_pipe_stdin = request.pipe_stdin;
        return SshCommandResult{0, "desktop entry saved\n"};
    });

    TargetStartupActionRequest request;
    request.action = TargetStartupAction::save;
    request.path = "/home/alex/.config/autostart/demo app.desktop";
    request.content = "[Desktop Entry]\nName=Demo\n";
    auto const result = backend.run_startup_action(request);

    std::vector<std::string> const expected = {"ssh",
                                               "user@host",
                                               "oitctl",
                                               "--remote-action-v1",
                                               "startup",
                                               "save",
                                               "--path",
                                               "'/home/alex/.config/autostart/demo app.desktop'",
                                               "--stdin"};
    require(captured == expected, "remote startup save argv mismatch");
    require(captured_input == request.content, "remote startup save stdin mismatch");
    require(captured_pipe_stdin, "remote startup save should pipe stdin");
    require(result.ok, "remote startup save should succeed");
}

void quotes_remote_service_action_arguments()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{1, "refusing unsafe unit name\n"};
    });

    auto const result = backend.run_service_action(
            TargetServiceActionRequest{TargetServiceAction::restart, "bad;unit.service", "system"});

    require(captured.size() >= 8, "quoted remote service action argv size mismatch");
    require(captured[7] == "'bad;unit.service'", "remote service unit should be shell quoted");
    require(!result.ok, "quoted remote service action should propagate remote failure");
}

void reports_remote_action_failures()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](SshCommandRequest const& request) {
        captured = request.argv;
        return SshCommandResult{1, "drop caches failed\n"};
    });

    auto const result = backend.run_disk_action(TargetDiskAction::drop_caches);

    std::vector<std::string> const expected = {
            "ssh", "user@host", "oitctl", "--remote-action-v1", "disk", "drop-caches"};
    require(captured == expected, "remote disk action argv mismatch");
    require(!result.ok, "remote disk action should fail");
    require(result.message.find("drop caches failed") != std::string::npos, "remote disk failure message mismatch");
}

void reports_remote_failures()
{
    SshTargetBackend backend("user@host", "oitctl", [](SshCommandRequest const&) {
        return SshCommandResult{255, "ssh: connect failed\n"};
    });

    try
    {
        (void)backend.sample(SampleOptions{});
    }
    catch (std::runtime_error const& error)
    {
        require(std::string(error.what()).find("remote OIT snapshot failed") != std::string::npos,
                "remote failure message mismatch");
        return;
    }

    require(false, "remote failure should throw");
}

} // namespace

void ssh_target_backend_tests(std::vector<Case>& cases)
{
    cases.push_back({"ssh target builds snapshot argv", builds_snapshot_argv});
    cases.push_back({"ssh target quotes remote snapshot argv", quotes_remote_snapshot_argv});
    cases.push_back({"ssh target samples remote snapshot", samples_remote_snapshot});
    cases.push_back({"ssh target advertises remote linux capabilities", advertises_remote_linux_capabilities});
    cases.push_back({"ssh target reads process details from remote wire", reads_process_details_from_remote_wire});
    cases.push_back({"ssh target falls back to snapshot process details", falls_back_to_snapshot_process_details});
    cases.push_back({"ssh target reads service details from remote wire", reads_service_details_from_remote_wire});
    cases.push_back({"ssh target falls back to snapshot service details", falls_back_to_snapshot_service_details});
    cases.push_back({"ssh target runs remote process action", runs_remote_process_action});
    cases.push_back({"ssh target runs remote service action", runs_remote_service_action});
    cases.push_back({"ssh target writes remote service override", writes_remote_service_override});
    cases.push_back({"ssh target runs remote startup enable", runs_remote_startup_enable});
    cases.push_back({"ssh target saves remote startup entry", saves_remote_startup_entry});
    cases.push_back({"ssh target quotes remote service action arguments", quotes_remote_service_action_arguments});
    cases.push_back({"ssh target reports remote action failures", reports_remote_action_failures});
    cases.push_back({"ssh target reports remote failures", reports_remote_failures});
}

} // namespace lt::test
