#pragma once

#include "target/TargetBackend.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lt
{

inline constexpr std::string_view remote_action_flag = "--remote-action-v1";

enum class TargetActionKind
{
    none,
    process,
    service,
    service_override,
    startup,
    disk,
};

struct TargetServiceOverrideCommand
{
    UnitName unit;
    std::string scope = "system";
    std::string content;
    bool content_from_stdin = false;
};

struct TargetActionCommand
{
    TargetActionKind kind = TargetActionKind::none;
    TargetProcessActionRequest process;
    TargetServiceActionRequest service;
    TargetServiceOverrideCommand service_override;
    TargetStartupActionRequest startup;
    bool startup_content_from_stdin = false;
    TargetDiskAction disk = TargetDiskAction::sync_all;
};

[[nodiscard]] std::optional<TargetProcessAction> parse_target_process_action(std::string_view value);
[[nodiscard]] std::optional<TargetServiceAction> parse_target_service_action(std::string_view value);
[[nodiscard]] std::optional<TargetStartupAction> parse_target_startup_action(std::string_view value);
[[nodiscard]] std::optional<TargetDiskAction> parse_target_disk_action(std::string_view value);
[[nodiscard]] std::string target_process_action_token(TargetProcessAction action);
[[nodiscard]] std::string target_service_action_token(TargetServiceAction action);
[[nodiscard]] std::string target_startup_action_token(TargetStartupAction action);
[[nodiscard]] std::string target_disk_action_token(TargetDiskAction action);
[[nodiscard]] std::optional<std::vector<int>> parse_cpu_list(std::string_view value);
[[nodiscard]] std::string cpu_list_token(std::vector<int> const& cpus);
[[nodiscard]] ActionResult run_target_action(TargetBackend const& target, TargetActionCommand const& command);
[[nodiscard]] std::vector<std::string>
build_remote_process_action_argv(std::string const& remote_oitctl, TargetProcessActionRequest const& request);
[[nodiscard]] std::vector<std::string>
build_remote_service_action_argv(std::string const& remote_oitctl, TargetServiceActionRequest const& request);
[[nodiscard]] std::vector<std::string>
build_remote_service_override_argv(std::string const& remote_oitctl, UnitName const& name, std::string const& scope);
[[nodiscard]] std::vector<std::string>
build_remote_startup_action_argv(std::string const& remote_oitctl, TargetStartupActionRequest const& request);
[[nodiscard]] std::vector<std::string>
build_remote_disk_action_argv(std::string const& remote_oitctl, TargetDiskAction action);

} // namespace lt
