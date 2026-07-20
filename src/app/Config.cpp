#include "app/Config.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string_view>

namespace lt
{

namespace
{

std::string trim(std::string value)
{
    auto const start = value.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return {};
    }
    auto const end = value.find_last_not_of(" \t\r\n");
    return value.substr(start, end - start + 1);
}

bool parse_bool(std::string_view value, bool fallback)
{
    if (value == "true" || value == "1" || value == "yes")
    {
        return true;
    }
    if (value == "false" || value == "0" || value == "no")
    {
        return false;
    }
    return fallback;
}

std::string unquote(std::string value)
{
    value = trim(std::move(value));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
    {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

} // namespace

ConfigStore::ConfigStore(std::filesystem::path path) : path_(std::move(path)) {}

std::filesystem::path ConfigStore::default_config_path()
{
    if (char const* xdg = std::getenv("XDG_CONFIG_HOME"))
    {
        return std::filesystem::path(xdg) / "oit" / "config.toml";
    }
    if (char const* home = std::getenv("HOME"))
    {
        return std::filesystem::path(home) / ".config" / "oit" / "config.toml";
    }
    return std::filesystem::path("oit.toml");
}

AppConfig ConfigStore::load() const
{
    AppConfig config;
    std::ifstream in(path_);
    if (!in)
    {
        return config;
    }

    std::string line;
    while (std::getline(in, line))
    {
        auto const comment = line.find('#');
        if (comment != std::string::npos)
        {
            line.erase(comment);
        }
        auto const equals = line.find('=');
        if (equals == std::string::npos)
        {
            continue;
        }
        auto const key = trim(line.substr(0, equals));
        auto value = trim(line.substr(equals + 1));

        try
        {
            if (key == "refresh_ms")
            {
                config.refresh_ms = std::stoi(value);
            }
            else if (key == "ui_scale")
            {
                config.ui_scale = std::stof(value);
            }
            else if (key == "auto_refresh")
            {
                config.auto_refresh = parse_bool(value, config.auto_refresh);
            }
            else if (key == "window_width")
            {
                config.window_width = std::stoi(value);
            }
            else if (key == "window_height")
            {
                config.window_height = std::stoi(value);
            }
            else if (key == "process_limit")
            {
                config.process_limit = static_cast<std::size_t>(std::stoul(value));
            }
            else if (key == "show_kernel_processes")
            {
                config.show_kernel_processes = parse_bool(value, config.show_kernel_processes);
            }
            else if (key == "color_values")
            {
                config.color_values = parse_bool(value, config.color_values);
            }
            else if (key == "theme")
            {
                config.theme = unquote(std::move(value));
            }
            else if (key == "active_tab")
            {
                config.active_tab = unquote(std::move(value));
            }
            else if (key == "process_view_mode")
            {
                config.process_view_mode = unquote(std::move(value));
            }
            else if (key == "startup_view_mode")
            {
                config.startup_view_mode = unquote(std::move(value));
            }
            else if (key == "connection_view_mode")
            {
                config.connection_view_mode = unquote(std::move(value));
            }
            else if (key == "resolve_hostnames")
            {
                config.resolve_hostnames = parse_bool(value, config.resolve_hostnames);
            }
            else if (key == "menubar_cpu")
            {
                config.menubar_cpu = parse_bool(value, config.menubar_cpu);
            }
            else if (key == "menubar_memory")
            {
                config.menubar_memory = parse_bool(value, config.menubar_memory);
            }
            else if (key == "menubar_gpu")
            {
                config.menubar_gpu = parse_bool(value, config.menubar_gpu);
            }
            else if (key == "menubar_network")
            {
                config.menubar_network = parse_bool(value, config.menubar_network);
            }
            else if (key == "keep_running_in_menubar")
            {
                config.keep_running_in_menubar = parse_bool(value, config.keep_running_in_menubar);
            }
        }
        catch (...)
        {
            // Keep config loading forgiving; malformed user config should not break
            // launch.
        }
    }

    return config;
}

void ConfigStore::save(AppConfig const& config) const
{
    auto const parent = path_.parent_path();
    if (!parent.empty())
    {
        std::filesystem::create_directories(parent);
    }
    std::ofstream out(path_);
    out << "auto_refresh = " << (config.auto_refresh ? "true" : "false") << "\n";
    out << "refresh_ms = " << config.refresh_ms << "\n";
    out << "ui_scale = " << config.ui_scale << "\n";
    out << "window_width = " << config.window_width << "\n";
    out << "window_height = " << config.window_height << "\n";
    out << "process_limit = " << config.process_limit << "\n";
    out << "show_kernel_processes = " << (config.show_kernel_processes ? "true" : "false") << "\n";
    out << "color_values = " << (config.color_values ? "true" : "false") << "\n";
    out << "theme = \"" << config.theme << "\"\n";
    out << "active_tab = \"" << config.active_tab << "\"\n";
    out << "process_view_mode = \"" << config.process_view_mode << "\"\n";
    out << "startup_view_mode = \"" << config.startup_view_mode << "\"\n";
    out << "connection_view_mode = \"" << config.connection_view_mode << "\"\n";
    out << "resolve_hostnames = " << (config.resolve_hostnames ? "true" : "false") << "\n";
    out << "menubar_cpu = " << (config.menubar_cpu ? "true" : "false") << "\n";
    out << "menubar_memory = " << (config.menubar_memory ? "true" : "false") << "\n";
    out << "menubar_gpu = " << (config.menubar_gpu ? "true" : "false") << "\n";
    out << "menubar_network = " << (config.menubar_network ? "true" : "false") << "\n";
    out << "keep_running_in_menubar = " << (config.keep_running_in_menubar ? "true" : "false") << "\n";
}

} // namespace lt
