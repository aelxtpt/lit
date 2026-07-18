#include "app/Command.hpp"

#include <charconv>
#include <sstream>
#include <string>
#include <string_view>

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
