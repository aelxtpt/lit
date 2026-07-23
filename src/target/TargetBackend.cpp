#include "target/TargetBackend.hpp"

#include <utility>

namespace lt
{

namespace
{

ActionResult unsupported(std::string feature)
{
    return {false, std::move(feature) + " is not supported by this target"};
}

} // namespace

ProcessDetails TargetBackend::read_process_details(Pid pid) const
{
    ProcessDetails details;
    details.info.pid = pid;
    return details;
}

ActionResult TargetBackend::run_process_action(TargetProcessActionRequest const&) const
{
    return unsupported("process action");
}

ServiceDetails TargetBackend::read_service_details(UnitName const& name, std::string scope, std::size_t) const
{
    ServiceDetails details;
    details.name = name;
    details.scope = std::move(scope);
    details.status_lines.push_back("service details are not supported by this target");
    return details;
}

ActionResult TargetBackend::run_service_action(TargetServiceActionRequest const&) const
{
    return unsupported("service action");
}

ActionResult
TargetBackend::write_service_override(UnitName const&, std::string, std::string const&) const
{
    return unsupported("service override");
}

ActionResult TargetBackend::run_startup_action(TargetStartupActionRequest const&) const
{
    return unsupported("startup action");
}

ActionResult TargetBackend::run_disk_action(TargetDiskAction) const
{
    return unsupported("disk action");
}

std::string target_os_name(TargetOs os)
{
    switch (os)
    {
        case TargetOs::Linux:
            return "Linux";
        case TargetOs::macos:
            return "macOS";
        case TargetOs::unsupported:
            return "Unsupported";
    }
    return "Unsupported";
}

} // namespace lt
