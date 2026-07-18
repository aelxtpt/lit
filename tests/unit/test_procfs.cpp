#include "Test.hpp"
#include "platform/linux/Netlink.hpp"
#include "platform/linux/Procfs.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace lt::test
{

namespace
{

std::filesystem::path temp_proc_dir()
{
    return std::filesystem::temp_directory_path() / ("oit-procfs-test-" + std::to_string(::getpid()));
}

void write_file(std::filesystem::path const& path, std::string const& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << content;
}

std::string stat_line(Pid pid, std::string const& name, Pid ppid)
{
    return std::to_string(pid) + " (" + name + ") S " + std::to_string(ppid) +
           " 0 0 0 -1 4194560 0 0 0 0 10 5 0 0 20 0 1 0 100 0 0 0 0 0 0 "
           "0 0 0 0 0 0 0 0 0 0 2 0 0";
}

void write_process_fixture(std::filesystem::path const& root, Pid pid, std::string const& name, Pid ppid)
{
    auto const base = root / std::to_string(pid);
    write_file(base / "stat", stat_line(pid, name, ppid));
    write_file(base / "status",
               "Name:\t" + name +
                       "\nUid:\t1000\t1000\t1000\t1000\n"
                       "Gid:\t1000\t1000\t1000\t1000\n");
    write_file(base / "cmdline", name + " --flag");
    write_file(base / "io", "read_bytes: 128\nwrite_bytes: 256\n");
    write_file(base / "cgroup", "0::/user.slice/demo.scope\n");
    std::filesystem::create_directories(base / "fd");
    std::filesystem::create_directories(base / "task" / std::to_string(pid));
    write_file(base / "task" / std::to_string(pid) / "status", "Name:\t" + name + "\n");
    write_file(base / "task" / std::to_string(pid) / "stat", stat_line(pid, name, ppid));
}

void parses_proc_stat_with_spaced_comm()
{
    auto const parsed = parse_proc_stat_line("1234 (my process) S 1 1234 1234 0 -1 4194560 10 0 "
                                             "1 0 100 50 0 0 20 5 3 0 "
                                             "9999 100000 250 18446744073709551615 1 2 3 4 5 6 7 "
                                             "8 9 10 11 12 4 14 15");
    require(parsed.has_value(), "stat line should parse");
    require(parsed->pid == 1234, "pid");
    require(parsed->comm == "my process", "comm");
    require(parsed->ppid == 1, "ppid");
    require(parsed->utime == 100, "utime");
    require(parsed->stime == 50, "stime");
    require(parsed->priority == 20, "priority");
    require(parsed->nice == 5, "nice");
    require(parsed->threads == 3, "threads");
    require(parsed->start_time == 9999, "start_time");
    require(parsed->processor == 14, "processor");
}

void parses_key_value_lines()
{
    auto const parsed = parse_key_value_lines({"Name:\tbash", "Uid:\t1000\t1000\t1000\t1000"});
    require(parsed.at("Name") == "bash", "name value");
    require(parsed.at("Uid") == "1000\t1000\t1000\t1000", "uid value");
}

void parses_memory_map_line()
{
    auto const parsed = parse_memory_map_line("55f2b000-55f2c000 r-xp 00000000 08:01 123 /usr/bin/demo");
    require(parsed.has_value(), "maps line should parse");
    require(parsed->start == 0x55f2b000, "start");
    require(parsed->end == 0x55f2c000, "end");
    require(parsed->permissions == "r-xp", "permissions");
    require(parsed->path == "/usr/bin/demo", "path");
}

void parses_proc_net_tcp_line()
{
    auto const parsed = parse_proc_net_socket_line("0: 0100007F:1F90 0200007F:0050 01 00000000:00000000 00:00000000 "
                                                   "00000000 1000 0 "
                                                   "424242 1 0000000000000000 20 4 30 10 -1",
                                                   "tcp4",
                                                   false);
    require(parsed.has_value(), "socket line should parse");
    require(parsed->local_address == "127.0.0.1", "local address");
    require(parsed->local_port == 8080, "local port");
    require(parsed->remote_address == "127.0.0.2", "remote address");
    require(parsed->remote_port == 80, "remote port");
    require(parsed->state == "ESTABLISHED", "state");
    require(parsed->inode == 424242, "inode");
}

void reads_process_parent_and_children()
{
    auto const root = temp_proc_dir();
    std::filesystem::remove_all(root);
    write_process_fixture(root, 50, "parent", 1);
    write_process_fixture(root, 100, "main", 50);
    write_process_fixture(root, 101, "child", 100);

    ProcfsProvider provider(root);
    auto const details = provider.read_process_details(100);
    require(details.info.pid == 100, "main process should load");
    require(details.parent.has_value(), "parent process should load");
    require(details.parent->pid == 50, "parent pid mismatch");
    require(details.children.size() == 1, "one direct child expected");
    require(details.children[0].pid == 101, "child pid mismatch");

    std::filesystem::remove_all(root);
}

} // namespace

void procfs_tests(std::vector<Case>& cases)
{
    cases.push_back({"parse /proc stat", parses_proc_stat_with_spaced_comm});
    cases.push_back({"parse key/value lines", parses_key_value_lines});
    cases.push_back({"parse memory map", parses_memory_map_line});
    cases.push_back({"parse proc net tcp", parses_proc_net_tcp_line});
    cases.push_back({"read process parent and children", reads_process_parent_and_children});
}

} // namespace lt::test
