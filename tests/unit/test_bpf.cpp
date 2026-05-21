#include "Test.hpp"
#include "platform/linux/BpfManager.hpp"

#include <string>
#include <unistd.h>

namespace lt::test
{
namespace
{

bool contains(std::string const& value, std::string const& needle)
{
    return value.find(needle) != std::string::npos;
}

void bpf_runtime_status_matches_build_capabilities()
{
    BpfManager manager;
    bool const loaded = manager.load();
    auto const status = manager.runtime_status();

#ifdef LIT_HAVE_LIBBPF
    require(status.available, "libbpf build should report eBPF available");
    require(contains(status.status, "libbpf"), "libbpf build should mention libbpf in status");
#else
    require(!status.available, "non-libbpf build should report eBPF unavailable");
    require(!loaded, "non-libbpf build should not load collectors");
#endif

#ifdef LIT_HAVE_BPF_SKELETONS
    require(!status.collectors.empty(), "BPF skeleton build should expose collector statuses");
    require(contains(status.collectors.front(), "proc_events"), "first BPF collector should be proc_events");
#endif

    if (geteuid() != 0)
    {
        require(!loaded, "unprivileged test run should not load BPF collectors");
        require(!status.loaded, "unprivileged status should report not loaded");
        require(!status.privileged, "unprivileged status should report no privilege");
#ifdef LIT_HAVE_LIBBPF
        require(contains(status.status, "root/CAP_BPF"), "unprivileged libbpf status should mention root/CAP_BPF");
#endif
    }
}

} // namespace

void bpf_tests(std::vector<Case>& cases)
{
    cases.push_back({"bpf runtime status matches build capabilities", bpf_runtime_status_matches_build_capabilities});
}

} // namespace lt::test
