#include "Test.hpp"

namespace lt::test
{
void actions_tests(std::vector<Case>& cases);
void bpf_tests(std::vector<Case>& cases);
void command_tests(std::vector<Case>& cases);
void config_tests(std::vector<Case>& cases);
void desktop_entries_tests(std::vector<Case>& cases);
void gui_connection_selection_tests(std::vector<Case>& cases);
void gui_disk_usage_tests(std::vector<Case>& cases);
void gui_hostname_resolver_tests(std::vector<Case>& cases);
void gui_privilege_tests(std::vector<Case>& cases);
void gui_target_tests(std::vector<Case>& cases);
void mac_disk_tests(std::vector<Case>& cases);
void mac_disk_actions_tests(std::vector<Case>& cases);
void mac_gpu_tests(std::vector<Case>& cases);
void mac_launchd_tests(std::vector<Case>& cases);
void mac_process_details_tests(std::vector<Case>& cases);
void mac_sensors_tests(std::vector<Case>& cases);
void menu_bar_metrics_tests(std::vector<Case>& cases);
void process_details_wire_tests(std::vector<Case>& cases);
void procfs_tests(std::vector<Case>& cases);
void service_details_wire_tests(std::vector<Case>& cases);
void severity_tests(std::vector<Case>& cases);
void snapshot_wire_tests(std::vector<Case>& cases);
void ssh_target_backend_tests(std::vector<Case>& cases);
void startup_tests(std::vector<Case>& cases);
void systemd_tests(std::vector<Case>& cases);
} // namespace lt::test

int main()
{
    std::vector<lt::test::Case> cases;
    lt::test::command_tests(cases);
    lt::test::config_tests(cases);
    lt::test::gui_connection_selection_tests(cases);
    lt::test::gui_disk_usage_tests(cases);
    lt::test::gui_hostname_resolver_tests(cases);
    lt::test::gui_privilege_tests(cases);
    lt::test::gui_target_tests(cases);
    lt::test::menu_bar_metrics_tests(cases);
    lt::test::process_details_wire_tests(cases);
    lt::test::service_details_wire_tests(cases);
    lt::test::severity_tests(cases);
    lt::test::snapshot_wire_tests(cases);
    lt::test::ssh_target_backend_tests(cases);
#if defined(OIT_PLATFORM_MACOS)
    lt::test::mac_disk_tests(cases);
    lt::test::mac_disk_actions_tests(cases);
    lt::test::mac_gpu_tests(cases);
    lt::test::mac_launchd_tests(cases);
    lt::test::mac_process_details_tests(cases);
    lt::test::mac_sensors_tests(cases);
#endif
#if defined(OIT_PLATFORM_LINUX)
    lt::test::actions_tests(cases);
    lt::test::bpf_tests(cases);
    lt::test::desktop_entries_tests(cases);
    lt::test::procfs_tests(cases);
    lt::test::startup_tests(cases);
    lt::test::systemd_tests(cases);
#endif
    return lt::test::run(cases);
}
