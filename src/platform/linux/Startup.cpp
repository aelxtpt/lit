#include "platform/linux/Startup.hpp"

#include "platform/linux/DesktopEntries.hpp"
#include "platform/linux/LinuxHelpers.hpp"

#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <pwd.h>
#include <set>
#include <sstream>
#include <string_view>
#include <sys/types.h>
#include <unistd.h>
#include <utility>

namespace lt
{

namespace
{

std::optional<std::string> user_name_from_uid(uid_t uid)
{
    if (passwd const* entry = getpwuid(uid); entry != nullptr && entry->pw_name != nullptr && entry->pw_name[0] != '\0')
    {
        return std::string(entry->pw_name);
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> home_from_uid(uid_t uid)
{
    if (passwd const* entry = getpwuid(uid); entry != nullptr && entry->pw_dir != nullptr && entry->pw_dir[0] != '\0')
    {
        return std::filesystem::path(entry->pw_dir);
    }
    return std::nullopt;
}

std::optional<uid_t> parse_uid_env(std::string_view name)
{
    std::string const key{name};
    char const* value = std::getenv(key.c_str());
    if (value == nullptr || value[0] == '\0')
    {
        return std::nullopt;
    }
    auto const parsed = linux_helpers::parse_u64(value);
    if (!parsed)
    {
        return std::nullopt;
    }
    return static_cast<uid_t>(*parsed);
}

std::filesystem::path default_home()
{
    if (auto const uid = parse_uid_env("PKEXEC_UID"))
    {
        if (auto const home = home_from_uid(*uid))
        {
            return *home;
        }
    }
    if (char const* home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
    {
        return home;
    }
    if (auto const home = home_from_uid(getuid()))
    {
        return *home;
    }
    return {};
}

void add_cron_paths_for_user(std::vector<std::filesystem::path>& paths,
                             std::set<std::string>& seen,
                             std::string const& user)
{
    if (user.empty() || seen.contains(user))
    {
        return;
    }
    seen.insert(user);
    paths.emplace_back(std::filesystem::path("/var/spool/cron") / user);
    paths.emplace_back(std::filesystem::path("/var/spool/cron/crontabs") / user);
}

std::vector<std::filesystem::path> default_cron_paths()
{
    std::vector<std::filesystem::path> paths{std::filesystem::path("/etc/crontab")};
    std::set<std::string> seen_users;
    add_cron_paths_for_user(paths, seen_users, "root");

    if (char const* sudo_user = std::getenv("SUDO_USER"); sudo_user != nullptr && sudo_user[0] != '\0')
    {
        add_cron_paths_for_user(paths, seen_users, sudo_user);
    }
    if (auto const pkexec_uid = parse_uid_env("PKEXEC_UID"))
    {
        if (auto const user = user_name_from_uid(*pkexec_uid))
        {
            add_cron_paths_for_user(paths, seen_users, *user);
        }
    }
    if (auto const user = user_name_from_uid(getuid()))
    {
        add_cron_paths_for_user(paths, seen_users, *user);
    }
    return paths;
}

void mark_duplicate_desktop_entries(std::vector<StartupEntry>& entries)
{
    std::map<std::string, std::vector<std::size_t>> by_file_name;
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].kind == "desktop" && !entries[i].path.empty())
        {
            by_file_name[std::filesystem::path(entries[i].path).filename().string()].push_back(i);
        }
    }

    for (auto const& [_, indexes] : by_file_name)
    {
        if (indexes.size() <= 1)
        {
            continue;
        }
        std::vector<std::string> paths;
        paths.reserve(indexes.size());
        for (auto const index : indexes)
        {
            paths.push_back(entries[index].path);
        }
        for (auto const index : indexes)
        {
            entries[index].duplicate = true;
            entries[index].duplicate_paths = paths;
        }
    }
}

void append_enabled_unit_files(std::vector<StartupEntry>& entries,
                               std::vector<std::string> const& lines,
                               std::string const& source,
                               std::string const& command_prefix)
{
    for (auto const& line : lines)
    {
        std::istringstream stream(line);
        std::string unit;
        std::string state;
        stream >> unit >> state;
        if (unit.empty() || (state != "enabled" && state != "enabled-runtime"))
        {
            continue;
        }
        entries.push_back(
                StartupEntry{unit, source, "systemd-unit", unit, command_prefix + unit, "", true, false, false, {}});
    }
}

} // namespace

StartupProvider::StartupProvider(std::filesystem::path home)
    : StartupProvider(
              std::move(home),
              "/etc/xdg/autostart",
              default_cron_paths(),
              [](std::string const& command) { return linux_helpers::run_command_lines(command); },
              [](std::filesystem::path const& path) { return linux_helpers::read_lines(path); })
{}

StartupProvider::StartupProvider(std::filesystem::path home,
                                 std::filesystem::path system_autostart_dir,
                                 std::vector<std::filesystem::path> cron_paths,
                                 LinesRunner lines_runner,
                                 FileLinesReader file_lines_reader)
    : home_(std::move(home))
    , system_autostart_dir_(std::move(system_autostart_dir))
    , cron_paths_(std::move(cron_paths))
    , lines_runner_(std::move(lines_runner))
    , file_lines_reader_(std::move(file_lines_reader))
{
    if (home_.empty())
    {
        home_ = default_home();
    }
}

std::vector<StartupEntry> StartupProvider::list_entries() const
{
    std::vector<StartupEntry> entries;
    for (auto part : {read_autostart_dir(system_autostart_dir_, "xdg-system"),
                      read_autostart_dir(home_ / ".config" / "autostart", "xdg-user"),
                      read_enabled_unit_files(),
                      read_reboot_cron()})
    {
        entries.insert(entries.end(), part.begin(), part.end());
    }
    mark_duplicate_desktop_entries(entries);
    return entries;
}

std::vector<StartupEntry> StartupProvider::read_autostart_dir(std::filesystem::path const& path,
                                                              std::string const& source) const
{
    std::vector<StartupEntry> entries;
    std::error_code ec;
    for (auto const& entry : std::filesystem::directory_iterator(path, ec))
    {
        if (!entry.is_regular_file() || entry.path().extension() != ".desktop")
        {
            continue;
        }
        if (auto parsed = parse_desktop_entry_file(entry.path(), source))
        {
            entries.push_back(std::move(*parsed));
        }
    }
    return entries;
}

std::vector<StartupEntry> StartupProvider::read_enabled_unit_files() const
{
    std::vector<StartupEntry> entries;
    auto const system_lines = lines_runner_("systemctl list-unit-files --no-legend --plain --no-pager "
                                            "--type=service --type=timer 2>/dev/null");
    append_enabled_unit_files(entries, system_lines, "systemd", "systemctl start ");

    auto const user_lines = lines_runner_("systemctl --user list-unit-files --no-legend --plain --no-pager "
                                          "--type=service --type=timer 2>/dev/null");
    append_enabled_unit_files(entries, user_lines, "systemd-user", "systemctl --user start ");
    return entries;
}

std::vector<StartupEntry> StartupProvider::read_reboot_cron() const
{
    std::vector<StartupEntry> entries;
    for (auto const& path : cron_paths_)
    {
        for (auto line : file_lines_reader_(path))
        {
            line = linux_helpers::trim(std::move(line));
            if (line.empty() || line.starts_with('#') || !line.starts_with("@reboot"))
            {
                continue;
            }
            entries.push_back(StartupEntry{"@reboot",
                                           path.string(),
                                           "cron",
                                           path.string(),
                                           linux_helpers::trim(line.substr(7)),
                                           "",
                                           true,
                                           false,
                                           false,
                                           {}});
        }
    }
    return entries;
}

} // namespace lt
