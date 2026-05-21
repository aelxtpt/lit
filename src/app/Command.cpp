#include "app/Command.hpp"

#include <charconv>
#include <sstream>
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
    out << "litctl 0.1.0\n\n"
        << "Usage:\n"
        << "  litctl [--once|--watch] [--json] [--processes N]\n\n"
        << "Options:\n"
        << "  -h, --help            Show this help text\n"
        << "  --version             Show version\n"
        << "  --once                Capture one snapshot and exit (default)\n"
        << "  --watch               Refresh in-place until interrupted\n"
        << "  --json                Render the snapshot as JSON\n"
        << "  -n, --processes N     Limit rendered processes, 0 means all\n"
        << "  --refresh-ms N        Watch refresh interval, minimum 100 ms\n"
        << "  --no-services         Skip systemd service collection\n"
        << "  --no-startup          Skip startup entry collection\n"
        << "  --no-connections      Skip socket/connection collection\n";
    return out.str();
}

} // namespace lt
