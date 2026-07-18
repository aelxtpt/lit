#pragma once

#include "model/Snapshot.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace lt
{

enum class TargetOs
{
    linux,
    macos,
    unsupported,
};

struct TargetIdentity
{
    TargetOs os = TargetOs::unsupported;
    std::string name;
    std::string version;
    std::string host_name;
    bool local = true;
};

struct TargetCapabilities
{
    bool processes = false;
    bool process_details = false;
    bool process_signals = false;
    bool process_tree_signals = false;
    bool process_group_signals = false;
    bool process_priority = false;
    bool process_cpu_affinity = false;
    bool process_cgroup_freeze = false;
    bool performance = false;
    bool disks = false;
    bool disk_actions = false;
    bool services = false;
    bool service_actions = false;
    bool service_overrides = false;
    bool startup_entries = false;
    bool startup_actions = false;
    bool connections = false;
    bool bpf_events = false;
    bool sensors = false;
    bool gpus = false;
};

struct SampleOptions
{
    bool collect_services = true;
    bool collect_startup = true;
    bool collect_connections = true;
};

enum class TargetProcessAction
{
    terminate,
    kill,
    terminate_tree,
    kill_tree,
    terminate_group,
    kill_group,
    stop,
    resume,
    freeze_cgroup,
    thaw_cgroup,
    set_priority,
    set_affinity,
};

struct TargetProcessActionRequest
{
    TargetProcessAction action = TargetProcessAction::terminate;
    Pid pid = 0;
    int nice = 0;
    std::vector<int> cpus;
};

enum class TargetServiceAction
{
    start,
    stop,
    restart,
    reload,
    enable,
    disable,
    mask,
    unmask,
    preset,
};

struct TargetServiceActionRequest
{
    TargetServiceAction action = TargetServiceAction::start;
    UnitName unit;
    std::string scope = "system";
};

enum class TargetStartupAction
{
    enable,
    disable,
    save,
};

struct TargetStartupActionRequest
{
    TargetStartupAction action = TargetStartupAction::enable;
    std::string path;
    std::string content;
};

enum class TargetDiskAction
{
    sync_all,
    trim_ssds,
    drop_caches,
};

class TargetBackend
{
public:
    virtual ~TargetBackend() = default;

    [[nodiscard]] virtual TargetIdentity identity() const = 0;
    [[nodiscard]] virtual TargetCapabilities capabilities() const = 0;
    [[nodiscard]] virtual SystemSnapshot sample(SampleOptions const& options) = 0;

    [[nodiscard]] virtual ProcessDetails read_process_details(Pid pid) const;
    [[nodiscard]] virtual ActionResult run_process_action(TargetProcessActionRequest const& request) const;
    [[nodiscard]] virtual ServiceDetails
    read_service_details(UnitName const& name, std::string scope = "system", std::size_t journal_lines = 80) const;
    [[nodiscard]] virtual ActionResult run_service_action(TargetServiceActionRequest const& request) const;
    [[nodiscard]] virtual ActionResult
    write_service_override(UnitName const& name, std::string scope, std::string const& content) const;
    [[nodiscard]] virtual ActionResult run_startup_action(TargetStartupActionRequest const& request) const;
    [[nodiscard]] virtual ActionResult run_disk_action(TargetDiskAction action) const;
};

std::string target_os_name(TargetOs os);

} // namespace lt
