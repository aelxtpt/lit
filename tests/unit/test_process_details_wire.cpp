#include "Test.hpp"
#include "model/ProcessDetailsWire.hpp"

#include <string>
#include <utility>
#include <vector>

namespace lt::test
{
namespace
{

ProcessInfo process_info(Pid pid, std::string name)
{
    ProcessInfo info;
    info.pid = pid;
    info.ppid = pid - 1;
    info.name = std::move(name);
    info.command = "/usr/bin/" + info.name;
    info.user = "alex";
    info.exe_path = "/usr/bin/" + info.name;
    info.cwd = "/tmp";
    info.state = "running";
    info.start_time_ticks = 11;
    info.total_cpu_ticks = 22;
    info.rss_bytes = 33;
    info.vms_bytes = 44;
    info.swap_bytes = 55;
    info.read_bytes = 66;
    info.write_bytes = 77;
    info.fd_count = 8;
    info.uid = 501;
    info.gid = 20;
    info.priority = 31;
    info.nice = 4;
    info.thread_count = 5;
    info.last_cpu = 2;
    return info;
}

ProcessDetails sample_details()
{
    ProcessDetails details;
    details.info = process_info(123, "worker");
    details.parent = process_info(1, "init");
    details.children.push_back(process_info(124, "worker-child"));

    ThreadInfo thread;
    thread.tid = 12301;
    thread.name = "main\tthread";
    thread.state = "sleeping";
    thread.cpu_percent = 1.25;
    thread.priority = 20;
    thread.nice = 0;
    details.threads.push_back(std::move(thread));

    details.fds.push_back(FileDescriptorInfo{.fd = 3, .target = "/tmp/data\nfile", .kind = "vnode"});
    details.maps.push_back(MemoryMapInfo{.start = 4096,
                                         .end = 8192,
                                         .permissions = "r-xp",
                                         .offset = 64,
                                         .device = "00:01",
                                         .inode = 99,
                                         .path = "/usr/lib/libdemo.dylib"});

    SocketInfo socket;
    socket.protocol = "tcp";
    socket.local_address = "127.0.0.1";
    socket.local_port = 8080;
    socket.remote_address = "127.0.0.2";
    socket.remote_port = 443;
    socket.state = "ESTABLISHED";
    socket.inode = 123456;
    socket.rx_bytes_per_sec = 2048;
    socket.tx_bytes_per_sec = 4096;
    socket.uid = 501;
    socket.pid = 123;
    socket.process_name = "worker";
    details.sockets.push_back(std::move(socket));

    details.environment["OIT_MODE"] = "remote";
    details.environment["SPECIAL"] = "tab\tnewline\nslash\\";
    details.credentials.real_uid = 501;
    details.credentials.effective_uid = 501;
    details.credentials.saved_uid = 501;
    details.credentials.fs_uid = 501;
    details.credentials.real_gid = 20;
    details.credentials.effective_gid = 20;
    details.credentials.saved_gid = 20;
    details.credentials.fs_gid = 20;
    details.credentials.capabilities_effective = "0000000000000000";
    details.credentials.capabilities_permitted = "0000000000000000";
    details.credentials.seccomp = "0";
    details.credentials.no_new_privs = "0";
    details.namespaces.links["mnt"] = "mnt:[4026531840]";
    details.cgroup.entries.push_back("0::/user.slice");
    return details;
}

void round_trips_process_details_wire()
{
    auto const wire = process_details_wire_text(sample_details());

    std::string error;
    auto const parsed = parse_process_details_wire(wire, error);
    require(parsed.has_value(), "process details wire should parse: " + error);

    require(parsed->info.pid == 123 && parsed->info.name == "worker", "details info mismatch");
    require(parsed->parent && parsed->parent->name == "init", "details parent mismatch");
    require(parsed->children.size() == 1 && parsed->children[0].pid == 124, "details children mismatch");
    require(parsed->threads.size() == 1 && parsed->threads[0].name == "main\tthread", "details thread mismatch");
    require(parsed->fds.size() == 1 && parsed->fds[0].target == "/tmp/data\nfile", "details fd mismatch");
    require(parsed->maps.size() == 1 && parsed->maps[0].inode == 99, "details map mismatch");
    require(parsed->sockets.size() == 1 && parsed->sockets[0].pid && *parsed->sockets[0].pid == 123,
            "details socket mismatch");
    require(parsed->environment.at("SPECIAL") == "tab\tnewline\nslash\\", "details environment mismatch");
    require(parsed->credentials.real_uid == 501 && parsed->credentials.real_gid == 20,
            "details credentials mismatch");
    require(parsed->namespaces.links.at("mnt") == "mnt:[4026531840]", "details namespace mismatch");
    require(parsed->cgroup.entries.size() == 1 && parsed->cgroup.entries[0] == "0::/user.slice",
            "details cgroup mismatch");
}

void rejects_invalid_process_details_wire()
{
    std::string error;
    auto const parsed = parse_process_details_wire("nope\n", error);
    require(!parsed.has_value(), "invalid process details wire should not parse");
    require(error == "invalid process details wire header", "invalid process details wire error mismatch");
}

} // namespace

void process_details_wire_tests(std::vector<Case>& cases)
{
    cases.push_back({"process details wire round trips", round_trips_process_details_wire});
    cases.push_back({"process details wire rejects invalid header", rejects_invalid_process_details_wire});
}

} // namespace lt::test
