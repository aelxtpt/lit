#include "platform/macos/MacDiskActions.hpp"

#include <unistd.h>

namespace lt
{

ActionResult run_macos_disk_action(TargetDiskAction action)
{
    switch (action)
    {
        case TargetDiskAction::sync_all:
            sync();
            return {true, "filesystem sync completed"};
        case TargetDiskAction::trim_ssds:
            return {false, "macOS does not expose a safe fstrim equivalent through OIT"};
        case TargetDiskAction::drop_caches:
            return {false, "macOS does not expose Linux drop_caches semantics"};
    }

    return {false, "unknown disk action"};
}

} // namespace lt
