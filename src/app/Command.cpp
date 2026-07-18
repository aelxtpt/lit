#include "app/Command.hpp"

#include "model/ProcessDetailsWire.hpp"
#include "model/ServiceDetailsWire.hpp"

#include <charconv>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace lt
{

namespace
{

std::optional<int> parse_int(std::string_view value)
{
    int parsed = 0;
    auto const* first = value.data();
    auto const* last = value.data() + value.size();
    auto const result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last)
    {
        return std::nullopt;
    }
    return parsed;
}

bool starts_with(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

void set_ssh_target(CommandLineOptions& options, std::string_view value, std::string_view source)
{
    if (value.empty() || value.front() == '-')
    {
        options.errors.emplace_back(std::string(source) + " requires a non-empty SSH target");
        return;
    }
    options.ssh_target = std::string(value);
}

void parse_remote_action(CommandLineOptions& options, int argc, char** argv, int& i)
{
    if (options.action)
    {
        options.errors.emplace_back("--remote-action-v1 can only be provided once");
        return;
    }
    if (i + 2 >= argc)
    {
        options.errors.emplace_back("--remote-action-v1 requires an action kind and action name");
        return;
    }

    std::string_view const kind(argv[++i]);
    std::string_view const action(argv[++i]);
    TargetActionCommand command;
    if (kind == "process")
    {
        auto const parsed = parse_target_process_action(action);
        if (!parsed)
        {
            options.errors.emplace_back("unknown process action: " + std::string(action));
            return;
        }
        command.kind = TargetActionKind::process;
        command.process.action = *parsed;
    }
    else if (kind == "service")
    {
        auto const parsed = parse_target_service_action(action);
        if (!parsed)
        {
            options.errors.emplace_back("unknown service action: " + std::string(action));
            return;
        }
        command.kind = TargetActionKind::service;
        command.service.action = *parsed;
    }
    else if (kind == "service-override")
    {
        if (action != "write")
        {
            options.errors.emplace_back("unknown service override action: " + std::string(action));
            return;
        }

        command.kind = TargetActionKind::service_override;
    }
    else if (kind == "startup")
    {
        auto const parsed = parse_target_startup_action(action);
        if (!parsed)
        {
            options.errors.emplace_back("unknown startup action: " + std::string(action));
            return;
        }

        command.kind = TargetActionKind::startup;
        command.startup.action = *parsed;
    }
    else if (kind == "disk")
    {
        auto const parsed = parse_target_disk_action(action);
        if (!parsed)
        {
            options.errors.emplace_back("unknown disk action: " + std::string(action));
            return;
        }
        command.kind = TargetActionKind::disk;
        command.disk = *parsed;
    }
    else
    {
        options.errors.emplace_back("unknown remote action kind: " + std::string(kind));
        return;
    }

    options.action = std::move(command);
}

void validate_remote_action(CommandLineOptions& options)
{
    if (!options.action)
    {
        return;
    }

    auto const& action = *options.action;
    switch (action.kind)
    {
        case TargetActionKind::process:
            if (action.process.pid <= 0)
            {
                options.errors.emplace_back("--remote-action-v1 process requires --pid");
            }
            if (action.process.action == TargetProcessAction::set_affinity && action.process.cpus.empty())
            {
                options.errors.emplace_back("--remote-action-v1 process set-affinity requires --cpus");
            }
            break;
        case TargetActionKind::service:
            if (action.service.unit.empty())
            {
                options.errors.emplace_back("--remote-action-v1 service requires --unit");
            }
            break;
        case TargetActionKind::service_override:
            if (action.service_override.unit.empty())
            {
                options.errors.emplace_back("--remote-action-v1 service-override requires --unit");
            }
            if (!action.service_override.content_from_stdin)
            {
                options.errors.emplace_back("--remote-action-v1 service-override requires --stdin");
            }
            break;
        case TargetActionKind::startup:
            if (action.startup.path.empty())
            {
                options.errors.emplace_back("--remote-action-v1 startup requires --path");
            }
            if (action.startup.action == TargetStartupAction::save && !action.startup_content_from_stdin)
            {
                options.errors.emplace_back("--remote-action-v1 startup save requires --stdin");
            }
            break;
        case TargetActionKind::disk:
            break;
        case TargetActionKind::none:
            options.errors.emplace_back("--remote-action-v1 requires an action");
            break;
    }
}

void validate_process_details_wire(CommandLineOptions& options)
{
    if (!options.process_details_wire)
    {
        return;
    }

    if (options.action)
    {
        options.errors.emplace_back("--process-details-wire-v1 cannot be combined with --remote-action-v1");
    }
    if (options.service_details_wire)
    {
        options.errors.emplace_back("--process-details-wire-v1 cannot be combined with --service-details-wire-v1");
    }
    if (options.process_details_pid <= 0)
    {
        options.errors.emplace_back("--process-details-wire-v1 requires --pid");
    }
}

void validate_service_details_wire(CommandLineOptions& options)
{
    if (!options.service_details_wire)
    {
        return;
    }

    if (options.action)
    {
        options.errors.emplace_back("--service-details-wire-v1 cannot be combined with --remote-action-v1");
    }
    if (options.service_details_unit.empty())
    {
        options.errors.emplace_back("--service-details-wire-v1 requires --unit");
    }
}

bool assign_service_unit(CommandLineOptions& options, std::string_view value)
{
    if (options.service_details_wire)
    {
        options.service_details_unit = std::string(value);
        return true;
    }

    if (!options.action)
    {
        options.errors.emplace_back(
                "--unit requires --remote-action-v1 service, --remote-action-v1 service-override, "
                "or --service-details-wire-v1");
        return false;
    }

    if (options.action->kind == TargetActionKind::service)
    {
        options.action->service.unit = std::string(value);
        return true;
    }

    if (options.action->kind == TargetActionKind::service_override)
    {
        options.action->service_override.unit = std::string(value);
        return true;
    }

    options.errors.emplace_back(
            "--unit requires --remote-action-v1 service, --remote-action-v1 service-override, "
            "or --service-details-wire-v1");
    return false;
}

bool assign_service_scope(CommandLineOptions& options, std::string_view value)
{
    if (options.service_details_wire)
    {
        options.service_details_scope = std::string(value);
        return true;
    }

    if (!options.action)
    {
        options.errors.emplace_back(
                "--scope requires --remote-action-v1 service, --remote-action-v1 service-override, "
                "or --service-details-wire-v1");
        return false;
    }

    if (options.action->kind == TargetActionKind::service)
    {
        options.action->service.scope = std::string(value);
        return true;
    }

    if (options.action->kind == TargetActionKind::service_override)
    {
        options.action->service_override.scope = std::string(value);
        return true;
    }

    options.errors.emplace_back(
            "--scope requires --remote-action-v1 service, --remote-action-v1 service-override, "
            "or --service-details-wire-v1");
    return false;
}

} // namespace

CommandLineOptions parse_command_line(int argc, char** argv)
{
    CommandLineOptions options;
    for (int i = 1; i < argc; ++i)
    {
        std::string_view const arg(argv[i]);
        if (arg == "--help" || arg == "-h")
        {
            options.help = true;
        }
        else if (arg == "--version")
        {
            options.version = true;
        }
        else if (arg == "--once")
        {
            options.once = true;
            options.watch = false;
        }
        else if (arg == "--watch")
        {
            options.watch = true;
            options.once = false;
        }
        else if (arg == "--json")
        {
            options.json = true;
        }
        else if (arg == "--snapshot-wire-v1")
        {
            options.snapshot_wire = true;
        }
        else if (arg == process_details_wire_flag)
        {
            if (options.process_details_wire)
            {
                options.errors.emplace_back("--process-details-wire-v1 can only be provided once");
                continue;
            }
            options.process_details_wire = true;
        }
        else if (arg == service_details_wire_flag)
        {
            if (options.service_details_wire)
            {
                options.errors.emplace_back("--service-details-wire-v1 can only be provided once");
                continue;
            }
            options.service_details_wire = true;
        }
        else if (arg == remote_action_flag)
        {
            parse_remote_action(options, argc, argv, i);
        }
        else if (arg == "--no-services")
        {
            options.include_services = false;
        }
        else if (arg == "--no-startup")
        {
            options.include_startup = false;
        }
        else if (arg == "--no-connections")
        {
            options.include_connections = false;
        }
        else if (arg == "--ssh")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--ssh requires an SSH target");
                continue;
            }
            set_ssh_target(options, argv[++i], "--ssh");
        }
        else if (arg == "--target")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--target requires local or ssh://HOST");
                continue;
            }
            std::string_view const target(argv[++i]);
            if (target == "local")
            {
                options.ssh_target.reset();
            }
            else if (starts_with(target, "ssh://"))
            {
                set_ssh_target(options, target.substr(6), "--target ssh://");
            }
            else
            {
                options.errors.emplace_back("--target must be local or ssh://HOST");
            }
        }
        else if (arg == "--remote-oitctl")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--remote-oitctl requires a command path");
                continue;
            }
            std::string_view const value(argv[++i]);
            if (value.empty())
            {
                options.errors.emplace_back("--remote-oitctl requires a command path");
                continue;
            }
            options.remote_oitctl = std::string(value);
        }
        else if (arg == "--pid")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--pid requires a numeric value");
                continue;
            }
            auto const parsed = parse_int(argv[++i]);
            if (!parsed || *parsed <= 0)
            {
                options.errors.emplace_back("--pid must be a positive integer");
                continue;
            }
            if (options.process_details_wire)
            {
                options.process_details_pid = static_cast<Pid>(*parsed);
                continue;
            }
            if (!options.action || options.action->kind != TargetActionKind::process)
            {
                options.errors.emplace_back("--pid requires --remote-action-v1 process or --process-details-wire-v1");
                continue;
            }
            options.action->process.pid = static_cast<Pid>(*parsed);
        }
        else if (arg == "--nice")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--nice requires a numeric value");
                continue;
            }
            auto const parsed = parse_int(argv[++i]);
            if (!parsed)
            {
                options.errors.emplace_back("--nice must be an integer");
                continue;
            }
            if (!options.action || options.action->kind != TargetActionKind::process)
            {
                options.errors.emplace_back("--nice requires --remote-action-v1 process");
                continue;
            }
            options.action->process.nice = *parsed;
        }
        else if (arg == "--cpus")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--cpus requires a comma-separated CPU list");
                continue;
            }
            auto const parsed = parse_cpu_list(argv[++i]);
            if (!parsed)
            {
                options.errors.emplace_back("--cpus must be a comma-separated list of non-negative integers");
                continue;
            }
            if (!options.action || options.action->kind != TargetActionKind::process)
            {
                options.errors.emplace_back("--cpus requires --remote-action-v1 process");
                continue;
            }
            options.action->process.cpus = *parsed;
        }
        else if (arg == "--unit")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--unit requires a service unit");
                continue;
            }
            std::string_view const value(argv[++i]);
            if (value.empty() || value.front() == '-')
            {
                options.errors.emplace_back("--unit requires a service unit");
                continue;
            }
            (void)assign_service_unit(options, value);
        }
        else if (arg == "--scope")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--scope requires system or user");
                continue;
            }
            std::string_view const value(argv[++i]);
            if (value.empty() || value.front() == '-')
            {
                options.errors.emplace_back("--scope requires system or user");
                continue;
            }
            (void)assign_service_scope(options, value);
        }
        else if (arg == "--journal-lines")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--journal-lines requires a numeric value");
                continue;
            }
            auto const parsed = parse_int(argv[++i]);
            if (!parsed || *parsed < 0)
            {
                options.errors.emplace_back("--journal-lines must be a non-negative integer");
                continue;
            }
            if (!options.service_details_wire)
            {
                options.errors.emplace_back("--journal-lines requires --service-details-wire-v1");
                continue;
            }
            options.service_details_journal_lines = static_cast<std::size_t>(*parsed);
        }
        else if (arg == "--stdin")
        {
            if (!options.action)
            {
                options.errors.emplace_back("--stdin requires --remote-action-v1 service-override or startup save");
                continue;
            }

            if (options.action->kind == TargetActionKind::service_override)
            {
                options.action->service_override.content_from_stdin = true;
                continue;
            }

            if (options.action->kind == TargetActionKind::startup &&
                options.action->startup.action == TargetStartupAction::save)
            {
                options.action->startup_content_from_stdin = true;
                continue;
            }

            options.errors.emplace_back("--stdin requires --remote-action-v1 service-override or startup save");
        }
        else if (arg == "--path")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--path requires a startup entry path");
                continue;
            }
            std::string_view const value(argv[++i]);
            if (value.empty() || value.front() == '-')
            {
                options.errors.emplace_back("--path requires a startup entry path");
                continue;
            }
            if (!options.action || options.action->kind != TargetActionKind::startup)
            {
                options.errors.emplace_back("--path requires --remote-action-v1 startup");
                continue;
            }

            options.action->startup.path = std::string(value);
        }
        else if (arg == "--processes" || arg == "-n")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--processes requires a numeric value");
                continue;
            }
            auto const parsed = parse_int(argv[++i]);
            if (!parsed || *parsed < 0)
            {
                options.errors.emplace_back("--processes must be a non-negative integer");
                continue;
            }
            options.process_limit = static_cast<std::size_t>(*parsed);
        }
        else if (arg == "--refresh-ms")
        {
            if (i + 1 >= argc)
            {
                options.errors.emplace_back("--refresh-ms requires a numeric value");
                continue;
            }
            auto const parsed = parse_int(argv[++i]);
            if (!parsed || *parsed < 100)
            {
                options.errors.emplace_back("--refresh-ms must be at least 100");
                continue;
            }
            options.refresh_ms = *parsed;
        }
        else
        {
            options.errors.emplace_back("unknown argument: " + std::string(arg));
        }
    }
    validate_remote_action(options);
    validate_process_details_wire(options);
    validate_service_details_wire(options);
    return options;
}

std::string command_line_help()
{
    std::ostringstream out;
    out << "oitctl 0.1.0\n\n"
        << "Usage:\n"
        << "  oitctl [--once|--watch] [--json] [--processes N]\n"
        << "  oitctl --ssh HOST [--once|--watch] [--json] [--processes N]\n\n"
        << "Options:\n"
        << "  -h, --help            Show this help text\n"
        << "  --version             Show version\n"
        << "  --once                Capture one snapshot and exit (default)\n"
        << "  --watch               Refresh in-place until interrupted\n"
        << "  --json                Render the snapshot as JSON\n"
        << "  --snapshot-wire-v1    Render the internal OIT snapshot wire format\n"
        << "  --ssh HOST            Attach to a remote Linux host over SSH\n"
        << "  --target TARGET       Target selector: local or ssh://HOST\n"
        << "  --remote-oitctl PATH  Remote oitctl command, default: oitctl\n"
        << "  -n, --processes N     Limit rendered processes, 0 means all\n"
        << "  --refresh-ms N        Watch refresh interval, minimum 100 ms\n"
        << "  --no-services         Skip service collection\n"
        << "  --no-startup          Skip startup entry collection\n"
        << "  --no-connections      Skip socket/connection collection\n";
    return out.str();
}

} // namespace lt
