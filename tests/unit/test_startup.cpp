#include "Test.hpp"
#include "platform/linux/Startup.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace lt::test
{
namespace
{

std::filesystem::path temp_startup_dir()
{
    return std::filesystem::temp_directory_path() / ("lit-startup-test-" + std::to_string(::getpid()));
}

void write_file(std::filesystem::path const& path, std::string const& content)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path);
    out << content;
}

StartupEntry const*
find_entry(std::vector<StartupEntry> const& entries, std::string const& name, std::string const& source)
{
    for (auto const& entry : entries)
    {
        if (entry.name == name && entry.source == source)
        {
            return &entry;
        }
    }
    return nullptr;
}

bool has_command(std::vector<StartupEntry> const& entries,
                 std::string const& kind,
                 std::string const& source,
                 std::string const& command)
{
    for (auto const& entry : entries)
    {
        if (entry.kind == kind && entry.source == source && entry.command == command)
        {
            return true;
        }
    }
    return false;
}

void lists_entries_from_all_startup_sources()
{
    auto const dir = temp_startup_dir();
    std::filesystem::remove_all(dir);
    auto const home = dir / "home";
    auto const system_autostart = dir / "system-autostart";
    auto const cron1 = dir / "etc-crontab";
    auto const cron2 = dir / "root-cron";

    write_file(system_autostart / "system.desktop",
               "[Desktop Entry]\n"
               "Name=System App\n"
               "Exec=/usr/bin/system-app\n");
    write_file(system_autostart / "hidden.desktop",
               "[Desktop Entry]\n"
               "Name=Hidden App\n"
               "Exec=/usr/bin/hidden\n"
               "Hidden=true\n");
    write_file(home / ".config" / "autostart" / "user.desktop",
               "[Desktop Entry]\n"
               "Name=User App\n"
               "Exec=/usr/bin/user-app --flag\n"
               "Icon=user-icon\n");
    write_file(home / ".config" / "autostart" / "system.desktop",
               "[Desktop Entry]\n"
               "Name=System App Override\n"
               "Exec=/usr/bin/user-system-override\n");

    std::vector<std::string> commands;
    StartupProvider provider(
            home,
            system_autostart,
            {cron1, cron2},
            [&](std::string const& command) {
                commands.push_back(command);
                if (command.find("systemctl --user") != std::string::npos)
                {
                    return std::vector<std::string>{"user-demo.service enabled", "user-disabled.timer disabled"};
                }
                return std::vector<std::string>{"demo.service enabled",
                                                "runtime.timer enabled-runtime",
                                                "disabled.service disabled",
                                                "static.service static"};
            },
            [&](std::filesystem::path const& path) {
                if (path == cron1)
                {
                    return std::vector<std::string>{"# comment", "", "@reboot   /usr/bin/from-cron"};
                }
                if (path == cron2)
                {
                    return std::vector<std::string>{"@daily /usr/bin/not-reboot", "@reboot\t/usr/bin/root-job --once"};
                }
                return std::vector<std::string>{};
            });

    auto const entries = provider.list_entries();
    require(commands.size() == 2, "startup should query system and user systemd units");
    require(commands.front().find("systemctl list-unit-files") != std::string::npos,
            "startup should query systemctl list-unit-files");
    require(commands[1].find("systemctl --user list-unit-files") != std::string::npos,
            "startup should query systemctl --user list-unit-files");

    auto const* system_entry = find_entry(entries, "System App", "xdg-system");
    require(system_entry != nullptr, "system XDG autostart entry missing");
    require(system_entry->kind == "desktop", "system XDG kind mismatch");
    require(system_entry->command == "/usr/bin/system-app", "system XDG command mismatch");

    auto const* user_entry = find_entry(entries, "User App", "xdg-user");
    require(user_entry != nullptr, "user XDG autostart entry missing");
    require(user_entry->icon == "user-icon", "user XDG icon mismatch");
    require(user_entry->command == "/usr/bin/user-app --flag", "user XDG command mismatch");

    auto const* hidden_entry = find_entry(entries, "Hidden App", "xdg-system");
    require(hidden_entry != nullptr, "Hidden=true XDG entry should be listed");
    require(hidden_entry->hidden, "Hidden=true XDG entry should preserve hidden");
    require(!hidden_entry->enabled, "Hidden=true XDG entry should be disabled");

    auto const* duplicate_entry = find_entry(entries, "System App Override", "xdg-user");
    require(duplicate_entry != nullptr, "duplicate user XDG entry missing");
    require(system_entry->duplicate, "system duplicate should be marked");
    require(duplicate_entry->duplicate, "user duplicate should be marked");
    require(duplicate_entry->duplicate_paths.size() == 2, "duplicate should list both paths");

    auto const* service = find_entry(entries, "demo.service", "systemd");
    require(service != nullptr, "enabled systemd service missing");
    require(service->kind == "systemd-unit", "systemd service kind mismatch");
    require(service->path == "demo.service", "systemd service path mismatch");
    require(service->command == "systemctl start demo.service", "systemd service command mismatch");
    require(service->enabled, "systemd service should be enabled");

    auto const* timer = find_entry(entries, "runtime.timer", "systemd");
    require(timer != nullptr, "enabled-runtime systemd timer missing");
    auto const* user_service = find_entry(entries, "user-demo.service", "systemd-user");
    require(user_service != nullptr, "enabled user systemd service missing");
    require(user_service->command == "systemctl --user start user-demo.service", "user systemd command mismatch");
    require(find_entry(entries, "disabled.service", "systemd") == nullptr,
            "disabled systemd service should be skipped");
    require(find_entry(entries, "static.service", "systemd") == nullptr, "static systemd service should be skipped");
    require(find_entry(entries, "user-disabled.timer", "systemd-user") == nullptr,
            "disabled user systemd timer should be skipped");

    require(has_command(entries, "cron", cron1.string(), "/usr/bin/from-cron"), "first @reboot cron entry missing");
    require(has_command(entries, "cron", cron2.string(), "/usr/bin/root-job --once"),
            "second @reboot cron entry missing");
    require(!has_command(entries, "cron", cron2.string(), "/usr/bin/not-reboot"),
            "non-@reboot cron line should be skipped");

    std::filesystem::remove_all(dir);
}

void tolerates_missing_startup_locations()
{
    auto const dir = temp_startup_dir();
    std::filesystem::remove_all(dir);

    int cron_reads = 0;
    StartupProvider provider(
            dir / "missing-home",
            dir / "missing-system-autostart",
            {dir / "missing-cron"},
            [](std::string const&) { return std::vector<std::string>{}; },
            [&](std::filesystem::path const&) {
                ++cron_reads;
                return std::vector<std::string>{};
            });

    auto const entries = provider.list_entries();
    require(entries.empty(), "missing startup locations should produce no entries");
    require(cron_reads == 1, "configured cron path should still be read once");
}

} // namespace

void startup_tests(std::vector<Case>& cases)
{
    cases.push_back({"startup lists entries from all sources", lists_entries_from_all_startup_sources});
    cases.push_back({"startup tolerates missing locations", tolerates_missing_startup_locations});
}

} // namespace lt::test
