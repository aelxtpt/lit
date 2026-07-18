#include "target/TargetFactory.hpp"

#include "target/SshTargetBackend.hpp"

#if defined(OIT_PLATFORM_LINUX)
    #include "platform/linux/LinuxBackend.hpp"
#elif defined(OIT_PLATFORM_MACOS)
    #include "platform/macos/MacBackend.hpp"
#endif

#include <memory>
#include <string>

namespace lt
{

namespace
{

class UnsupportedBackend final : public TargetBackend
{
public:
    [[nodiscard]] TargetIdentity identity() const override
    {
        return TargetIdentity{TargetOs::unsupported, "Unsupported OS", "", "", true};
    }

    [[nodiscard]] TargetCapabilities capabilities() const override { return {}; }

    [[nodiscard]] SystemSnapshot sample(SampleOptions const&) override
    {
        SystemSnapshot snapshot;
        snapshot.bpf.status = "no OIT target backend is available for this operating system";
        return snapshot;
    }
};

} // namespace

std::unique_ptr<TargetBackend> create_local_target_backend()
{
#if defined(OIT_PLATFORM_LINUX)
    return std::make_unique<LocalLinuxBackend>();
#elif defined(OIT_PLATFORM_MACOS)
    return std::make_unique<LocalMacBackend>();
#else
    return std::make_unique<UnsupportedBackend>();
#endif
}

std::unique_ptr<TargetBackend> create_ssh_linux_target_backend(std::string ssh_target, std::string remote_oitctl)
{
    return std::make_unique<SshTargetBackend>(std::move(ssh_target), std::move(remote_oitctl));
}

} // namespace lt
