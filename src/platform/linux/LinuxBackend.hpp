#pragma once

#include "platform/linux/Actions.hpp"
#include "platform/linux/LinuxSampler.hpp"
#include "platform/linux/Procfs.hpp"
#include "platform/linux/Systemd.hpp"
#include "target/TargetBackend.hpp"

namespace lt
{

class LocalLinuxBackend final : public TargetBackend
{
public:
    [[nodiscard]] TargetIdentity identity() const override;
    [[nodiscard]] TargetCapabilities capabilities() const override;
    [[nodiscard]] SystemSnapshot sample(SampleOptions const& options) override;
    [[nodiscard]] ProcessDetails read_process_details(Pid pid) const override;
    [[nodiscard]] ActionResult run_process_action(TargetProcessActionRequest const& request) const override;
    [[nodiscard]] ServiceDetails
    read_service_details(UnitName const& name, std::string scope = "system", std::size_t journal_lines = 80) const override;
    [[nodiscard]] ActionResult run_service_action(TargetServiceActionRequest const& request) const override;
    [[nodiscard]] ActionResult
    write_service_override(UnitName const& name, std::string scope, std::string const& content) const override;
    [[nodiscard]] ActionResult run_startup_action(TargetStartupActionRequest const& request) const override;
    [[nodiscard]] ActionResult run_disk_action(TargetDiskAction action) const override;

private:
    LinuxSampler sampler_;
    ProcfsProvider procfs_;
    SystemdProvider systemd_;
    ProcessController process_controller_;
};

} // namespace lt
