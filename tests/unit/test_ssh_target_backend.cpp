#include "Test.hpp"
#include "model/SnapshotWire.hpp"
#include "target/SshTargetBackend.hpp"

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
                                            .active_state = "active",
                                            .sub_state = "running"});
    return snapshot;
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
    cases.push_back({"ssh target reports remote failures", reports_remote_failures});
}

} // namespace lt::test
