#pragma once

#include "target/TargetBackend.hpp"

#include <functional>
#include <string>
#include <vector>

namespace lt
{

struct SshCommandResult
{
    int exit_code = 1;
    std::string output;
};

using SshCommandRunner = std::function<SshCommandResult(std::vector<std::string> const& argv)>;

[[nodiscard]] std::vector<std::string>
build_ssh_snapshot_argv(std::string const& ssh_target,
                        std::string const& remote_oitctl,
                        SampleOptions const& options);

class SshTargetBackend final : public TargetBackend
{
public:
    SshTargetBackend(std::string ssh_target, std::string remote_oitctl, SshCommandRunner runner = {});

    [[nodiscard]] TargetIdentity identity() const override;
    [[nodiscard]] TargetCapabilities capabilities() const override;
    [[nodiscard]] SystemSnapshot sample(SampleOptions const& options) override;
    [[nodiscard]] ProcessDetails read_process_details(Pid pid) const override;
    [[nodiscard]] ActionResult run_process_action(TargetProcessActionRequest const& request) const override;
    [[nodiscard]] ServiceDetails
    read_service_details(UnitName const& name,
                         std::string scope = "system",
                         std::size_t journal_lines = 80) const override;
    [[nodiscard]] ActionResult run_service_action(TargetServiceActionRequest const& request) const override;
    [[nodiscard]] ActionResult run_disk_action(TargetDiskAction action) const override;

private:
    [[nodiscard]] SystemSnapshot sample_remote(SampleOptions const& options) const;
    [[nodiscard]] ActionResult run_remote_action(std::vector<std::string> const& remote_argv) const;

    std::string ssh_target_;
    std::string remote_oitctl_;
    SshCommandRunner runner_;
};

} // namespace lt
