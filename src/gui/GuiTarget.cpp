#include "gui/GuiTarget.hpp"

#include "target/TargetFactory.hpp"

#include <sstream>
#include <string_view>
#include <utility>

namespace lt
{
namespace
{

bool starts_with(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

void set_ssh_target(GuiTargetConfig& config, std::string_view value, std::string_view source)
{
    if (value.empty() || value.front() == '-')
    {
        config.errors.emplace_back(std::string(source) + " requires a non-empty SSH target");
        return;
    }

    config.ssh_target = std::string(value);
}

} // namespace

GuiTargetConfig parse_gui_target_args(int argc, char** argv)
{
    GuiTargetConfig config;
    for (int i = 1; i < argc; ++i)
    {
        std::string_view const arg(argv[i]);
        if (arg == "--help" || arg == "-h")
        {
            config.help = true;
        }
        else if (arg == "--ssh")
        {
            if (i + 1 >= argc)
            {
                config.errors.emplace_back("--ssh requires an SSH target");
                continue;
            }
            set_ssh_target(config, argv[++i], "--ssh");
        }
        else if (arg == "--target")
        {
            if (i + 1 >= argc)
            {
                config.errors.emplace_back("--target requires local or ssh://HOST");
                continue;
            }

            std::string_view const target(argv[++i]);
            if (target == "local")
            {
                config.ssh_target.reset();
            }
            else if (starts_with(target, "ssh://"))
            {
                set_ssh_target(config, target.substr(6), "--target ssh://");
            }
            else
            {
                config.errors.emplace_back("--target must be local or ssh://HOST");
            }
        }
        else if (arg == "--remote-oitctl")
        {
            if (i + 1 >= argc)
            {
                config.errors.emplace_back("--remote-oitctl requires a command path");
                continue;
            }

            std::string_view const value(argv[++i]);
            if (value.empty())
            {
                config.errors.emplace_back("--remote-oitctl requires a command path");
                continue;
            }
            config.remote_oitctl = std::string(value);
        }
        else
        {
            config.errors.emplace_back("unknown argument: " + std::string(arg));
        }
    }

    return config;
}

std::string gui_target_help()
{
    std::ostringstream out;
    out << "oit-gui 0.1.0\n\n"
        << "Usage:\n"
        << "  oit-gui [--target local|ssh://HOST]\n"
        << "  oit-gui --ssh HOST [--remote-oitctl PATH]\n\n"
        << "Options:\n"
        << "  -h, --help            Show this help text\n"
        << "  --ssh HOST            Attach to a remote Linux host over SSH\n"
        << "  --target TARGET       Target selector: local or ssh://HOST\n"
        << "  --remote-oitctl PATH  Remote oitctl command, default: oitctl\n";
    return out.str();
}

std::string gui_target_label(GuiTargetConfig const& config)
{
    if (config.ssh_target)
    {
        return "ssh://" + *config.ssh_target;
    }
    return "local";
}

TargetBackendFactory make_target_backend_factory(GuiTargetConfig const& config)
{
    if (config.ssh_target)
    {
        auto ssh_target = *config.ssh_target;
        auto remote_oitctl = config.remote_oitctl;
        return [ssh_target = std::move(ssh_target), remote_oitctl = std::move(remote_oitctl)] {
            return create_ssh_linux_target_backend(ssh_target, remote_oitctl);
        };
    }

    return [] { return create_local_target_backend(); };
}

} // namespace lt
