#include "Test.hpp"
#include "model/SnapshotWire.hpp"

#include <string>
#include <vector>

namespace lt::test
{
namespace
{

SystemSnapshot sample_snapshot()
{
    SystemSnapshot snapshot;
    snapshot.performance.distro = "Linux\tRemote";
    snapshot.performance.kernel_release = "6.10.1";
    snapshot.performance.uptime = std::chrono::seconds{1234};
    snapshot.performance.load1 = 1.25;
    snapshot.performance.load5 = 0.75;
    snapshot.performance.load15 = 0.5;
    snapshot.performance.memory.total_bytes = 1024;
    snapshot.performance.memory.available_bytes = 768;
    snapshot.performance.memory.pressure_some_avg10 = 0.12;
    snapshot.performance.cpus.push_back(CpuCoreSample{.id = "cpu0", .user = 10, .system = 5, .idle = 85});
    snapshot.performance.mounts.push_back(MountSample{.source = "/dev/sda1",
                                                       .mount_point = "/",
                                                       .filesystem = "ext4",
                                                       .options = "rw,noatime",
                                                       .total_bytes = 1000,
                                                       .used_bytes = 400,
                                                       .available_bytes = 600,
                                                       .used_percent = 40.0});
    snapshot.performance.networks.push_back(
            NetworkInterfaceSample{.name = "eth0", .rx_bytes = 10, .tx_bytes = 20, .up = true});
    snapshot.performance.gpus.push_back(GpuSample{.card = "card0",
                                                   .vendor = "AMD",
                                                   .device = "demo",
                                                   .driver = "amdgpu",
                                                   .usage_percent = 42.0,
                                                   .usage_available = true,
                                                   .vram_used_bytes = 256,
                                                   .vram_total_bytes = 1024});
    snapshot.bpf.available = true;
    snapshot.bpf.loaded = true;
    snapshot.bpf.status = "loaded\nok";
    snapshot.bpf.collectors = {"proc", "net"};

    ProcessRow process;
    process.info.pid = 42;
    process.info.ppid = 1;
    process.info.name = "worker";
    process.info.command = "/usr/bin/worker --flag";
    process.info.user = "root";
    process.info.exe_path = "/usr/bin/worker";
    process.info.cwd = "/srv";
    process.info.state = "running";
    process.info.rss_bytes = 512;
    process.info.fd_count = 7;
    process.info.uid = 0;
    process.info.gid = 0;
    process.info.thread_count = 3;
    process.metrics.cpu_percent = 12.5;
    process.metrics.rss_bytes = 512;
    process.metrics.severity_score = 0.9;
    snapshot.processes.push_back(std::move(process));

    snapshot.services.push_back(ServiceUnit{.name = "demo.service",
                                            .scope = "system",
                                            .load_state = "loaded",
                                            .active_state = "active",
                                            .sub_state = "running",
                                            .description = "Demo Service",
                                            .kind = "service"});
    snapshot.startup_entries.push_back(StartupEntry{.name = "Demo",
                                                    .source = "xdg-user",
                                                    .kind = "desktop",
                                                    .path = "/home/user/.config/autostart/demo.desktop",
                                                    .command = "demo --start",
                                                    .icon = "demo",
                                                    .enabled = true,
                                                    .duplicate = true,
                                                    .duplicate_paths = {"/etc/xdg/autostart/demo.desktop",
                                                                        "/home/user/.config/autostart/demo.desktop"}});

    SocketInfo socket;
    socket.protocol = "tcp4";
    socket.local_address = "127.0.0.1";
    socket.local_port = 8080;
    socket.remote_address = "127.0.0.1";
    socket.remote_port = 52000;
    socket.state = "ESTABLISHED";
    socket.pid = 42;
    socket.process_name = "worker";
    snapshot.connections.push_back(std::move(socket));

    snapshot.process_events.push_back(ProcessEvent{.timestamp_ns = 100, .pid = 42, .ppid = 1, .kind = "exec"});
    return snapshot;
}

void round_trips_snapshot_wire()
{
    auto const original = sample_snapshot();
    auto const wire = snapshot_wire_text(original);

    std::string error;
    auto const parsed = parse_snapshot_wire(wire, error);
    require(parsed.has_value(), "snapshot wire should parse: " + error);
    require(parsed->performance.distro == original.performance.distro, "distro mismatch");
    require(parsed->performance.kernel_release == "6.10.1", "kernel mismatch");
    require(parsed->performance.uptime.count() == 1234, "uptime mismatch");
    require(parsed->performance.cpus.size() == 1 && parsed->performance.cpus[0].id == "cpu0", "cpu mismatch");
    require(parsed->performance.mounts.size() == 1 && parsed->performance.mounts[0].mount_point == "/",
            "mount mismatch");
    require(parsed->performance.networks.size() == 1 && parsed->performance.networks[0].up, "network mismatch");
    require(parsed->performance.gpus.size() == 1 && parsed->performance.gpus[0].usage_available,
            "gpu usage availability mismatch");
    require(parsed->bpf.status == "loaded\nok", "bpf status escape mismatch");
    require(parsed->bpf.collectors.size() == 2 && parsed->bpf.collectors[1] == "net", "bpf collectors mismatch");
    require(parsed->processes.size() == 1 && parsed->processes[0].info.pid == 42, "process mismatch");
    require(parsed->processes[0].metrics.cpu_percent == 12.5, "process metric mismatch");
    require(parsed->services.size() == 1 && parsed->services[0].name == "demo.service", "service mismatch");
    require(parsed->startup_entries.size() == 1 && parsed->startup_entries[0].duplicate_paths.size() == 2,
            "startup duplicate path mismatch");
    require(parsed->connections.size() == 1 && parsed->connections[0].pid && *parsed->connections[0].pid == 42,
            "socket pid mismatch");
    require(parsed->process_events.size() == 1 && parsed->process_events[0].kind == "exec", "event mismatch");
}

void rejects_invalid_snapshot_wire()
{
    std::string error;
    auto const parsed = parse_snapshot_wire("not-oit\n", error);
    require(!parsed.has_value(), "invalid header should fail");
    require(error == "invalid snapshot wire header", "invalid header message mismatch");
}

void accepts_legacy_gpu_rows_without_usage_availability()
{
    std::string error;
    auto const parsed = parse_snapshot_wire(
            "OIT-SNAPSHOT-V1\nGPU\tcard0\tNVIDIA\tdemo\tnvidia\t0\t0\t0\n", error);

    require(parsed.has_value(), "legacy GPU row should parse: " + error);
    require(parsed->performance.gpus.size() == 1, "legacy GPU row missing");
    require(!parsed->performance.gpus[0].usage_available, "legacy GPU usage should be unavailable");
}

} // namespace

void snapshot_wire_tests(std::vector<Case>& cases)
{
    cases.push_back({"snapshot wire round trips", round_trips_snapshot_wire});
    cases.push_back({"snapshot wire rejects invalid header", rejects_invalid_snapshot_wire});
    cases.push_back({"snapshot wire accepts legacy gpu rows", accepts_legacy_gpu_rows_without_usage_availability});
}

} // namespace lt::test
