#include "Test.hpp"
#include "model/SnapshotWire.hpp"
#include "target/SshTargetBackend.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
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

void samples_remote_snapshot()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](std::vector<std::string> const& argv) {
        captured = argv;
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

void advertises_read_only_linux_capabilities()
{
    SshTargetBackend backend("user@host", "oitctl", [](std::vector<std::string> const&) {
        return SshCommandResult{0, snapshot_wire_text(remote_snapshot())};
    });

    auto const capabilities = backend.capabilities();
    require(capabilities.process_details, "ssh target should advertise process details");
    require(capabilities.bpf_events, "ssh target should advertise bpf event snapshots");
    require(capabilities.sensors, "ssh target should advertise sensor snapshots");
    require(capabilities.gpus, "ssh target should advertise gpu snapshots");
    require(!capabilities.service_actions, "ssh target should not advertise service actions yet");
}

void reads_process_details_from_snapshot()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](std::vector<std::string> const& argv) {
        captured = argv;
        return SshCommandResult{0, snapshot_wire_text(remote_details_snapshot())};
    });

    auto const details = backend.read_process_details(100);

    require(contains_arg(captured, "--no-services"), "details snapshot should skip services");
    require(contains_arg(captured, "--no-startup"), "details snapshot should skip startup entries");
    require(!contains_arg(captured, "--no-connections"), "details snapshot should collect connections");
    require(details.info.name == "remote-worker", "remote details process mismatch");
    require(details.info.command == "/usr/bin/remote-worker", "remote details command mismatch");
    require(details.parent && details.parent->name == "systemd", "remote details parent mismatch");
    require(details.children.size() == 1 && details.children[0].name == "remote-child",
            "remote details children mismatch");
    require(details.sockets.size() == 1 && details.sockets[0].local_port == 8080, "remote details sockets mismatch");
    require(details.credentials.real_uid == 42 && details.credentials.real_gid == 43,
            "remote details credentials mismatch");
}

void reads_service_details_from_snapshot()
{
    std::vector<std::string> captured;
    SshTargetBackend backend("user@host", "oitctl", [&](std::vector<std::string> const& argv) {
        captured = argv;
        return SshCommandResult{0, snapshot_wire_text(remote_snapshot())};
    });

    auto const details = backend.read_service_details("ssh.service", "system");

    require(!contains_arg(captured, "--no-services"), "service details snapshot should collect services");
    require(contains_arg(captured, "--no-startup"), "service details snapshot should skip startup entries");
    require(contains_arg(captured, "--no-connections"), "service details snapshot should skip connections");
    require(details.name == "ssh.service", "remote service details name mismatch");
    require(details.description == "OpenSSH server", "remote service details description mismatch");
    require(details.load_state == "loaded", "remote service details load state mismatch");
    require(details.active_state == "active", "remote service details active state mismatch");
    require(details.sub_state == "running", "remote service details sub state mismatch");
    require(details.unit_file_state == "service", "remote service details kind mismatch");
    require(!details.status_lines.empty(), "remote service details should include status context");
}

void reports_remote_failures()
{
    SshTargetBackend backend("user@host", "oitctl", [](std::vector<std::string> const&) {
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
    cases.push_back({"ssh target samples remote snapshot", samples_remote_snapshot});
    cases.push_back({"ssh target advertises read-only linux capabilities", advertises_read_only_linux_capabilities});
    cases.push_back({"ssh target reads process details from snapshot", reads_process_details_from_snapshot});
    cases.push_back({"ssh target reads service details from snapshot", reads_service_details_from_snapshot});
    cases.push_back({"ssh target reports remote failures", reports_remote_failures});
}

} // namespace lt::test
