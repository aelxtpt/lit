#include "Test.hpp"
#include "platform/macos/MacProcessDetails.hpp"

#include <algorithm>
#include <sys/proc_info.h>
#include <unistd.h>

namespace lt::test
{
namespace
{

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

} // namespace

void mac_process_details_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac process details maps thread properties", maps_thread_properties});
    cases.push_back({"mac process details falls back for missing thread fields",
                     falls_back_for_missing_thread_fields});
    cases.push_back({"mac process details reads current process threads", reads_current_process_threads});
}

} // namespace lt::test
