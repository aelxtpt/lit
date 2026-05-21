#include "platform/linux/DesktopEntries.hpp"

#include "platform/linux/LinuxHelpers.hpp"

#include <fstream>
#include <sstream>
#include <unordered_map>

namespace lt
{

namespace
{

bool parse_bool_value(std::string const& value, bool fallback)
{
    if (value == "true" || value == "True" || value == "1")
    {
        return true;
    }
    if (value == "false" || value == "False" || value == "0")
    {
        return false;
    }
    return fallback;
}

} // namespace

std::optional<StartupEntry> parse_desktop_entry_file(std::filesystem::path const& path, std::string source)
{
    std::unordered_map<std::string, std::string> keys;
    bool in_desktop_entry = false;
    for (auto line : linux_helpers::read_lines(path))
    {
        line = linux_helpers::trim(std::move(line));
        if (line.empty() || line.starts_with('#'))
        {
            continue;
        }
        if (line.starts_with('[') && line.ends_with(']'))
        {
            in_desktop_entry = line == "[Desktop Entry]";
            continue;
        }
        if (!in_desktop_entry)
        {
            continue;
        }
        auto const equals = line.find('=');
        if (equals == std::string::npos)
        {
            continue;
        }
        keys.emplace(line.substr(0, equals), line.substr(equals + 1));
    }

    if (keys.empty())
    {
        return std::nullopt;
    }

    StartupEntry entry;
    entry.name = keys.contains("Name") ? keys.at("Name") : path.stem().string();
    entry.source = std::move(source);
    entry.kind = "desktop";
    entry.path = path.string();
    entry.command = keys.contains("Exec") ? keys.at("Exec") : "";
    entry.icon = keys.contains("Icon") ? keys.at("Icon") : "";
    entry.hidden = keys.contains("Hidden") && parse_bool_value(keys.at("Hidden"), false);
    bool const autostart_enabled =
            !keys.contains("X-GNOME-Autostart-enabled") || parse_bool_value(keys.at("X-GNOME-Autostart-enabled"), true);
    entry.enabled = autostart_enabled && !entry.hidden;
    return entry;
}

ActionResult set_desktop_entry_hidden(std::filesystem::path const& path, bool hidden)
{
    auto text = linux_helpers::read_text_file(path);
    if (!text)
    {
        return {false, "desktop entry not found: " + path.string()};
    }

    std::istringstream in(*text);
    std::ostringstream out;
    std::string line;
    bool in_desktop_entry = false;
    bool saw_desktop_entry = false;
    bool wrote_hidden = false;
    while (std::getline(in, line))
    {
        if (line.starts_with('[') && line.ends_with(']'))
        {
            if (in_desktop_entry && !wrote_hidden)
            {
                out << "Hidden=" << (hidden ? "true" : "false") << "\n";
                wrote_hidden = true;
            }
            in_desktop_entry = line == "[Desktop Entry]";
            saw_desktop_entry = saw_desktop_entry || in_desktop_entry;
        }

        if (in_desktop_entry && line.starts_with("Hidden="))
        {
            out << "Hidden=" << (hidden ? "true" : "false") << "\n";
            wrote_hidden = true;
            continue;
        }
        out << line << "\n";
    }

    if (!saw_desktop_entry)
    {
        return {false, "desktop entry group not found: " + path.string()};
    }
    if (in_desktop_entry && !wrote_hidden)
    {
        out << "Hidden=" << (hidden ? "true" : "false") << "\n";
    }

    std::ofstream file(path, std::ios::trunc);
    if (!file)
    {
        return {false, "cannot write desktop entry: " + path.string()};
    }
    file << out.str();
    if (!file)
    {
        return {false, "failed writing desktop entry: " + path.string()};
    }
    return {true, std::string(hidden ? "disabled " : "enabled ") + path.string()};
}

ActionResult write_desktop_entry_file(std::filesystem::path const& path, std::string const& content)
{
    if (linux_helpers::trim(content).empty())
    {
        return {false, "desktop entry content is empty"};
    }
    if (content.size() > 128U * 1024U)
    {
        return {false, "desktop entry content is too large"};
    }
    if (content.find("[Desktop Entry]") == std::string::npos)
    {
        return {false, "desktop entry group not found: " + path.string()};
    }

    std::ofstream file(path, std::ios::trunc);
    if (!file)
    {
        return {false, "cannot write desktop entry: " + path.string()};
    }
    file << content;
    if (!content.ends_with('\n'))
    {
        file << '\n';
    }
    if (!file)
    {
        return {false, "failed writing desktop entry: " + path.string()};
    }
    return {true, "saved " + path.string()};
}

} // namespace lt
