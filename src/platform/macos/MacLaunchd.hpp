#pragma once

#include "target/TargetBackend.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lt
{

struct MacLaunchdCommand
{
    std::vector<std::string> argv;
    std::string success_message;
    std::string failure_message;
};

[[nodiscard]] bool is_safe_launchd_label(std::string_view value);
[[nodiscard]] std::string launchd_domain_for_scope(std::string_view scope);
[[nodiscard]] std::string launchd_scope_for_plist_path(std::filesystem::path const& path);
[[nodiscard]] std::string launchd_target(std::string_view scope, std::string_view label);
[[nodiscard]] std::optional<std::string> launchd_label_from_plist_path(std::filesystem::path const& path);
[[nodiscard]] bool is_editable_launchd_plist_path(std::filesystem::path const& path);
[[nodiscard]] std::map<std::string, bool> parse_launchd_enabled_states(std::vector<std::string> const& lines);
void apply_launchd_print_details(ServiceDetails& details, std::vector<std::string> const& lines);

[[nodiscard]] std::optional<MacLaunchdCommand>
build_launchd_service_command(TargetServiceActionRequest const& request, std::string& error);
[[nodiscard]] std::optional<MacLaunchdCommand>
build_launchd_startup_command(TargetStartupActionRequest const& request, std::string& error);

[[nodiscard]] ActionResult run_launchd_service_action(TargetServiceActionRequest const& request);
[[nodiscard]] ActionResult run_launchd_startup_action(TargetStartupActionRequest const& request);
[[nodiscard]] ActionResult write_launchd_plist_file(std::filesystem::path const& path, std::string const& content);

} // namespace lt
