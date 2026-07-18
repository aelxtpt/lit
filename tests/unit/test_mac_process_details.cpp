#include "Test.hpp"
#include "platform/macos/MacProcessDetails.hpp"

#include <algorithm>
#include <cstring>
#include <mach/vm_prot.h>
#include <string>
#include <sys/proc_info.h>
#include <unistd.h>
#include <vector>

namespace lt::test
{
namespace
{

std::vector<char> procargs_buffer(std::vector<std::string> const& argv, std::vector<std::string> const& environment)
{
    std::vector<char> buffer(sizeof(int), '\0');
    auto const argc = static_cast<int>(argv.size());
    std::memcpy(buffer.data(), &argc, sizeof(argc));

    auto append_c_string = [&](std::string const& value) {
        buffer.insert(buffer.end(), value.begin(), value.end());
        buffer.push_back('\0');
    };

    append_c_string(argv.empty() ? "/bin/test" : argv.front());
    buffer.push_back('\0');
    buffer.push_back('\0');
    for (auto const& arg : argv)
    {
        append_c_string(arg);
    }

    for (auto const& item : environment)
    {
        append_c_string(item);
    }

    buffer.push_back('\0');
    return buffer;
}

void maps_thread_properties()
{
    MacThreadProperties properties;
    properties.id = 12'345'678'901ULL;
    properties.name = "worker";
    properties.run_state = TH_STATE_RUNNING;
    properties.cpu_usage_scaled = 250;
    properties.priority = 47;

    auto const thread = mac_thread_info_from_properties(properties);
    require(thread.tid == 12'345'678'901LL, "mac thread id mismatch");
    require(thread.name == "worker", "mac thread name mismatch");
    require(thread.state == "running", "mac thread state mismatch");
    require(thread.cpu_percent == 25.0, "mac thread cpu percent mismatch");
    require(thread.priority == 47, "mac thread priority mismatch");
}

void falls_back_for_missing_thread_fields()
{
    MacThreadProperties properties;
    properties.id = 99;
    properties.run_state = -1;
    properties.cpu_usage_scaled = -10;

    auto const thread = mac_thread_info_from_properties(properties);
    require(thread.tid == 99, "fallback mac thread id mismatch");
    require(thread.name == "99", "fallback mac thread name mismatch");
    require(thread.state == "unknown", "fallback mac thread state mismatch");
    require(thread.cpu_percent == 0.0, "fallback mac thread cpu percent mismatch");
}

void reads_current_process_threads()
{
    auto const threads = MacProcessDetailsProvider().read_threads(static_cast<Pid>(getpid()));
    require(!threads.empty(), "current mac process should expose at least one thread");
    require(std::all_of(threads.begin(), threads.end(), [](ThreadInfo const& thread) { return thread.tid > 0; }),
            "mac process threads should expose positive ids");
}

void maps_memory_region_permissions()
{
    require(mac_memory_permissions(0) == "---", "empty mac memory permissions mismatch");
    require(mac_memory_permissions(VM_PROT_READ) == "r--", "read mac memory permissions mismatch");
    require(mac_memory_permissions(VM_PROT_WRITE) == "-w-", "write mac memory permissions mismatch");
    require(mac_memory_permissions(VM_PROT_EXECUTE) == "--x", "execute mac memory permissions mismatch");
    require(mac_memory_permissions(VM_PROT_READ | VM_PROT_EXECUTE) == "r-x",
            "read execute mac memory permissions mismatch");
}

void maps_memory_region_properties()
{
    MacMemoryRegionProperties properties;
    properties.address = 0x1000;
    properties.size = 0x2000;
    properties.protection = VM_PROT_READ | VM_PROT_EXECUTE;
    properties.offset = 0x4000;
    properties.inode = 17;
    properties.path = "/usr/lib/example.dylib";

    auto const map = mac_memory_map_from_properties(properties);
    require(map.start == 0x1000, "mac memory map start mismatch");
    require(map.end == 0x3000, "mac memory map end mismatch");
    require(map.permissions == "r-x", "mac memory map permissions mismatch");
    require(map.offset == 0x4000, "mac memory map offset mismatch");
    require(map.inode == 17, "mac memory map inode mismatch");
    require(map.path == "/usr/lib/example.dylib", "mac memory map path mismatch");
}

void reads_current_process_maps()
{
    auto const maps = MacProcessDetailsProvider().read_maps(static_cast<Pid>(getpid()));
    require(!maps.empty(), "current mac process should expose memory maps");
    require(std::all_of(maps.begin(), maps.end(), [](MemoryMapInfo const& map) { return map.end > map.start; }),
            "mac process memory maps should expose positive ranges");
}

void parses_procargs_environment()
{
    auto const environment = mac_environment_from_procargs(
            procargs_buffer({"/bin/app", "--mode", "inspect"}, {"A=1", "EMPTY=", "IGNORED", "B=two=parts"}));

    require(environment.size() == 3, "mac procargs environment size mismatch");
    require(environment.at("A") == "1", "mac procargs environment A mismatch");
    require(environment.at("EMPTY").empty(), "mac procargs empty environment value mismatch");
    require(environment.at("B") == "two=parts", "mac procargs environment B mismatch");
}

void rejects_truncated_procargs_environment()
{
    std::vector<char> buffer(sizeof(int), '\0');
    auto const environment = mac_environment_from_procargs(buffer);

    require(environment.empty(), "truncated mac procargs environment should be empty");
}

void reads_current_process_environment()
{
    auto const environment = MacProcessDetailsProvider().read_environment(static_cast<Pid>(getpid()));
    require(!environment.empty(), "current mac process should expose environment variables");
}

void maps_process_io_counters()
{
    auto const counters = mac_process_io_counters(128, 256);

    require(counters.read_bytes == 128, "mac process io read bytes mismatch");
    require(counters.write_bytes == 256, "mac process io write bytes mismatch");
}

void reads_current_process_io_counters()
{
    auto const counters = MacProcessDetailsProvider().read_io_counters(static_cast<Pid>(getpid()));

    require(counters.has_value(), "current mac process should expose rusage io counters");
}

} // namespace

void mac_process_details_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac process details maps thread properties", maps_thread_properties});
    cases.push_back({"mac process details falls back for missing thread fields",
                     falls_back_for_missing_thread_fields});
    cases.push_back({"mac process details reads current process threads", reads_current_process_threads});
    cases.push_back({"mac process details maps memory permissions", maps_memory_region_permissions});
    cases.push_back({"mac process details maps memory region properties", maps_memory_region_properties});
    cases.push_back({"mac process details reads current process maps", reads_current_process_maps});
    cases.push_back({"mac process details parses procargs environment", parses_procargs_environment});
    cases.push_back({"mac process details rejects truncated procargs environment",
                     rejects_truncated_procargs_environment});
    cases.push_back({"mac process details reads current process environment", reads_current_process_environment});
    cases.push_back({"mac process details maps process io counters", maps_process_io_counters});
    cases.push_back({"mac process details reads current process io counters", reads_current_process_io_counters});
}

} // namespace lt::test
