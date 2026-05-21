#include "Test.hpp"
#include "platform/linux/DesktopEntries.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace lt::test
{
namespace
{

std::filesystem::path temp_desktop_dir()
{
    return std::filesystem::temp_directory_path() / ("lit-desktop-test-" + std::to_string(::getpid()));
}

void write_file(std::filesystem::path const& path, std::string const& content)
{
    std::ofstream out(path);
    out << content;
}

void parses_desktop_entry_metadata()
{
    auto const dir = temp_desktop_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto const path = dir / "example.desktop";

    write_file(path,
               "[Desktop Entry]\n"
               "Name=Example App\n"
               "Exec=/usr/bin/example --flag\n"
               "Icon=example-icon\n"
               "X-GNOME-Autostart-enabled=false\n");

    auto const entry = parse_desktop_entry_file(path, "xdg-user");
    require(entry.has_value(), "desktop entry should parse");
    require(entry->name == "Example App", "desktop name mismatch");
    require(entry->command == "/usr/bin/example --flag", "desktop command mismatch");
    require(entry->icon == "example-icon", "desktop icon mismatch");
    require(entry->source == "xdg-user", "desktop source mismatch");
    require(entry->kind == "desktop", "desktop kind mismatch");
    require(entry->path == path.string(), "desktop path mismatch");
    require(!entry->enabled, "autostart-enabled=false should disable entry");

    std::filesystem::remove_all(dir);
}

void hidden_desktop_entry_is_preserved_as_disabled()
{
    auto const dir = temp_desktop_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto const path = dir / "hidden.desktop";

    write_file(path,
               "[Desktop Entry]\n"
               "Name=Hidden App\n"
               "Exec=/usr/bin/hidden\n"
               "Hidden=true\n");

    auto const entry = parse_desktop_entry_file(path, "xdg-user");
    require(entry.has_value(), "Hidden=true desktop entry should still parse");
    require(entry->hidden, "Hidden=true should be preserved");
    require(!entry->enabled, "Hidden=true should disable entry");

    std::filesystem::remove_all(dir);
}

void toggles_hidden_key_in_desktop_entry()
{
    auto const dir = temp_desktop_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto const path = dir / "toggle.desktop";

    write_file(path,
               "[Desktop Entry]\n"
               "Name=Toggle App\n"
               "Exec=/usr/bin/toggle\n");

    auto result = set_desktop_entry_hidden(path, true);
    require(result.ok, "setting Hidden=true should succeed");
    auto entry = parse_desktop_entry_file(path, "xdg-user");
    require(entry.has_value(), "updated desktop entry should parse");
    require(entry->hidden, "Hidden=true should be written");
    require(!entry->enabled, "Hidden=true should disable autostart");

    result = set_desktop_entry_hidden(path, false);
    require(result.ok, "setting Hidden=false should succeed");
    entry = parse_desktop_entry_file(path, "xdg-user");
    require(entry.has_value(), "re-enabled desktop entry should parse");
    require(!entry->hidden, "Hidden=false should be written");
    require(entry->enabled, "Hidden=false should enable autostart");

    std::filesystem::remove_all(dir);
}

void writes_valid_desktop_entry_content()
{
    auto const dir = temp_desktop_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto const path = dir / "edit.desktop";

    auto result = write_desktop_entry_file(path,
                                           "[Desktop Entry]\n"
                                           "Name=Edited App\n"
                                           "Exec=/usr/bin/edited");
    require(result.ok, "valid desktop entry content should save");
    auto const entry = parse_desktop_entry_file(path, "xdg-user");
    require(entry.has_value(), "saved desktop entry should parse");
    require(entry->name == "Edited App", "saved desktop name mismatch");
    require(entry->command == "/usr/bin/edited", "saved desktop exec mismatch");

    result = write_desktop_entry_file(path, "Name=Broken\n");
    require(!result.ok, "content without Desktop Entry group should fail");

    std::filesystem::remove_all(dir);
}

void parser_only_uses_desktop_entry_group()
{
    auto const dir = temp_desktop_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    auto const path = dir / "fallback-name.desktop";

    write_file(path,
               "[Other]\n"
               "Name=Wrong\n"
               "Exec=/bin/wrong\n"
               "\n"
               "[Desktop Entry]\n"
               "Exec=/bin/true\n");

    auto const entry = parse_desktop_entry_file(path, "xdg-system");
    require(entry.has_value(), "desktop entry group should parse");
    require(entry->name == "fallback-name", "missing Name should fall back to file stem");
    require(entry->command == "/bin/true", "parser should ignore keys outside Desktop Entry group");
    require(entry->enabled, "entry without disable key should be enabled");

    std::filesystem::remove_all(dir);
}

} // namespace

void desktop_entries_tests(std::vector<Case>& cases)
{
    cases.push_back({"desktop entries parse metadata", parses_desktop_entry_metadata});
    cases.push_back(
            {"desktop entries preserve hidden entries as disabled", hidden_desktop_entry_is_preserved_as_disabled});
    cases.push_back({"desktop entries toggle Hidden key", toggles_hidden_key_in_desktop_entry});
    cases.push_back({"desktop entries save edited content", writes_valid_desktop_entry_content});
    cases.push_back({"desktop entries respect Desktop Entry group", parser_only_uses_desktop_entry_group});
}

} // namespace lt::test
