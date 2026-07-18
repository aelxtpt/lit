#include "Test.hpp"
#include "model/ServiceDetailsWire.hpp"

#include <string>
#include <vector>

namespace lt::test
{
namespace
{

ServiceDetails sample_service_details()
{
    ServiceDetails details;
    details.name = "demo.service";
    details.scope = "system";
    details.description = "Demo Service";
    details.load_state = "loaded";
    details.active_state = "active";
    details.sub_state = "running";
    details.unit_file_state = "enabled";
    details.fragment_path = "/etc/systemd/system/demo.service";
    details.main_pid = "123";
    details.exec_main_status = "0";
    details.memory_current = "1048576";
    details.cpu_usage_nsec = "5000";
    details.invocation_id = "abcd";
    details.source_path = "/etc/systemd/system/demo.service";
    details.drop_in_paths = "/etc/systemd/system/demo.service.d/override.conf";
    details.wants = {"network-online.target", "multi-user.target"};
    details.requires_units = {"basic.target"};
    details.after = {"network.target"};
    details.before = {"shutdown.target"};
    details.status_lines = {"Loaded: loaded", "Active:\tactive"};
    details.journal_lines = {"2026-07-18 service started", "line with\nnewline"};
    details.unit_file_lines = {"[Service]", "ExecStart=/usr/bin/demo"};
    return details;
}

void round_trips_service_details_wire()
{
    auto const wire = service_details_wire_text(sample_service_details());

    std::string error;
    auto const parsed = parse_service_details_wire(wire, error);
    require(parsed.has_value(), "service details wire should parse: " + error);

    require(parsed->name == "demo.service", "service details name mismatch");
    require(parsed->scope == "system", "service details scope mismatch");
    require(parsed->description == "Demo Service", "service details description mismatch");
    require(parsed->unit_file_state == "enabled", "service details unit file state mismatch");
    require(parsed->main_pid == "123", "service details main pid mismatch");
    require(parsed->wants.size() == 2 && parsed->wants[0] == "network-online.target",
            "service details wants mismatch");
    require(parsed->requires_units.size() == 1 && parsed->requires_units[0] == "basic.target",
            "service details requires mismatch");
    require(parsed->after.size() == 1 && parsed->after[0] == "network.target", "service details after mismatch");
    require(parsed->before.size() == 1 && parsed->before[0] == "shutdown.target",
            "service details before mismatch");
    require(parsed->status_lines.size() == 2 && parsed->status_lines[1] == "Active:\tactive",
            "service details status mismatch");
    require(parsed->journal_lines.size() == 2 && parsed->journal_lines[1] == "line with\nnewline",
            "service details journal mismatch");
    require(parsed->unit_file_lines.size() == 2 && parsed->unit_file_lines[0] == "[Service]",
            "service details unit file mismatch");
}

void rejects_invalid_service_details_wire()
{
    std::string error;
    auto const parsed = parse_service_details_wire("nope\n", error);
    require(!parsed.has_value(), "invalid service details wire should not parse");
    require(error == "invalid service details wire header", "invalid service details wire error mismatch");
}

} // namespace

void service_details_wire_tests(std::vector<Case>& cases)
{
    cases.push_back({"service details wire round trips", round_trips_service_details_wire});
    cases.push_back({"service details wire rejects invalid header", rejects_invalid_service_details_wire});
}

} // namespace lt::test
