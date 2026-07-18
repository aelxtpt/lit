#include "platform/linux/LinuxBackend.hpp"

#include "platform/linux/DiskActions.hpp"
#include "platform/linux/DesktopEntries.hpp"
#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Sysfs.hpp"

#include <sys/utsname.h>
#include <utility>

namespace lt
{

namespace
{

std::string kernel_release()
{
    utsname uts{};
    if (uname(&uts) != 0)
    {
        return {};
    }
    return uts.release;
}

ActionResult run_linux_process_action(ProcessController const& controller, TargetProcessActionRequest const& request)
{
    switch (request.action)
    {
        case TargetProcessAction::terminate:
            return controller.terminate(request.pid);
        case TargetProcessAction::kill:
            return controller.kill(request.pid);
        case TargetProcessAction::terminate_tree:
            return controller.terminate_tree(request.pid);
        case TargetProcessAction::kill_tree:
            return controller.kill_tree(request.pid);
        case TargetProcessAction::terminate_group:
            return controller.terminate_group(request.pid);
        case TargetProcessAction::kill_group:
            return controller.kill_group(request.pid);
        case TargetProcessAction::stop:
            return controller.stop(request.pid);
        case TargetProcessAction::resume:
            return controller.resume(request.pid);
        case TargetProcessAction::freeze_cgroup:
            return controller.freeze_cgroup(request.pid);
        case TargetProcessAction::thaw_cgroup:
            return controller.thaw_cgroup(request.pid);
        case TargetProcessAction::set_priority:
            return controller.set_priority(request.pid, request.nice);
        case TargetProcessAction::set_affinity:
            return controller.set_affinity(request.pid, request.cpus);
    }
    return {false, "unknown process action"};
}

ActionResult run_linux_service_action(SystemdProvider const& systemd, TargetServiceActionRequest const& request)
{
    switch (request.action)
    {
        case TargetServiceAction::start:
            return systemd.start(request.unit, request.scope);
        case TargetServiceAction::stop:
            return systemd.stop(request.unit, request.scope);
        case TargetServiceAction::restart:
            return systemd.restart(request.unit, request.scope);
        case TargetServiceAction::reload:
            return systemd.reload(request.unit, request.scope);
        case TargetServiceAction::enable:
            return systemd.enable(request.unit, request.scope);
        case TargetServiceAction::disable:
            return systemd.disable(request.unit, request.scope);
        case TargetServiceAction::mask:
            return systemd.mask(request.unit, request.scope);
        case TargetServiceAction::unmask:
            return systemd.unmask(request.unit, request.scope);
        case TargetServiceAction::preset:
            return systemd.preset(request.unit, request.scope);
    }
    return {false, "unknown service action"};
}

} // namespace

TargetIdentity LocalLinuxBackend::identity() const
{
    return TargetIdentity{
            TargetOs::linux,
            "Linux",
            kernel_release(),
            linux_helpers::trim(linux_helpers::read_text_file("/proc/sys/kernel/hostname").value_or("")),
            true};
}

TargetCapabilities LocalLinuxBackend::capabilities() const
{
    TargetCapabilities capabilities;
    capabilities.processes = true;
    capabilities.process_details = true;
    capabilities.process_signals = true;
    capabilities.process_tree_signals = true;
    capabilities.process_group_signals = true;
    capabilities.process_priority = true;
    capabilities.process_cpu_affinity = true;
    capabilities.process_cgroup_freeze = true;
    capabilities.performance = true;
    capabilities.disks = true;
    capabilities.disk_actions = true;
    capabilities.services = true;
    capabilities.service_actions = true;
    capabilities.service_overrides = true;
    capabilities.startup_entries = true;
    capabilities.startup_actions = true;
    capabilities.connections = true;
    capabilities.bpf_events = true;
    capabilities.sensors = true;
    capabilities.gpus = true;
    return capabilities;
}

SystemSnapshot LocalLinuxBackend::sample(SampleOptions const& options)
{
    sampler_.set_collect_services(options.collect_services);
    sampler_.set_collect_startup(options.collect_startup);
    sampler_.set_collect_connections(options.collect_connections);
    return sampler_.sample();
}

ProcessDetails LocalLinuxBackend::read_process_details(Pid pid) const
{
    return procfs_.read_process_details(pid);
}

ActionResult LocalLinuxBackend::run_process_action(TargetProcessActionRequest const& request) const
{
    return run_linux_process_action(process_controller_, request);
}

ServiceDetails
LocalLinuxBackend::read_service_details(UnitName const& name, std::string scope, std::size_t journal_lines) const
{
    return systemd_.read_details(name, std::move(scope), journal_lines);
}

ActionResult LocalLinuxBackend::run_service_action(TargetServiceActionRequest const& request) const
{
    return run_linux_service_action(systemd_, request);
}

ActionResult
LocalLinuxBackend::write_service_override(UnitName const& name, std::string scope, std::string const& content) const
{
    return systemd_.write_override(name, std::move(scope), content);
}

ActionResult LocalLinuxBackend::run_startup_action(TargetStartupActionRequest const& request) const
{
    switch (request.action)
    {
        case TargetStartupAction::enable:
            return set_desktop_entry_hidden(request.path, false);
        case TargetStartupAction::disable:
            return set_desktop_entry_hidden(request.path, true);
        case TargetStartupAction::save:
            return write_desktop_entry_file(request.path, request.content);
    }
    return {false, "unknown startup action"};
}

ActionResult LocalLinuxBackend::run_disk_action(TargetDiskAction action) const
{
    return run_linux_disk_action(action);
}

} // namespace lt
