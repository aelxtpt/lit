#include "Test.hpp"
#include "platform/macos/MacDiskActions.hpp"

#include <vector>

namespace lt::test
{
namespace
{

void sync_all_is_supported()
{
    auto const result = run_macos_disk_action(TargetDiskAction::sync_all);
    require(result.ok, "macOS sync action should succeed");
    require(result.message == "filesystem sync completed", "macOS sync message mismatch");
}

void linux_specific_disk_actions_are_rejected()
{
    auto const trim = run_macos_disk_action(TargetDiskAction::trim_ssds);
    require(!trim.ok, "macOS trim should be unsupported");
    require(trim.message == "macOS does not expose a safe fstrim equivalent through OIT",
            "macOS trim unsupported message mismatch");

    auto const drop = run_macos_disk_action(TargetDiskAction::drop_caches);
    require(!drop.ok, "macOS drop caches should be unsupported");
    require(drop.message == "macOS does not expose Linux drop_caches semantics",
            "macOS drop caches unsupported message mismatch");
}

} // namespace

void mac_disk_actions_tests(std::vector<Case>& cases)
{
    cases.push_back({"mac disk actions sync", sync_all_is_supported});
    cases.push_back({"mac disk actions reject linux-specific actions", linux_specific_disk_actions_are_rejected});
}

} // namespace lt::test
