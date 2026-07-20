#include "Test.hpp"
#include "app/Config.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace lt::test
{
namespace
{

std::filesystem::path temp_config_dir()
{
    return std::filesystem::temp_directory_path() / ("oit-config-test-" + std::to_string(::getpid()));
}

void saves_and_loads_gui_preferences()
{
    auto const dir = temp_config_dir();
    std::filesystem::remove_all(dir);

    ConfigStore const store(dir / "config.toml");
    AppConfig config;
    config.auto_refresh = false;
    config.refresh_ms = 1750;
    config.ui_scale = 1.25F;
    config.window_width = 1710;
    config.window_height = 980;
    config.process_limit = 77;
    config.show_kernel_processes = false;
    config.color_values = false;
    config.theme = "dark-plus";
    config.active_tab = "events";
    config.process_view_mode = "tree";
    config.startup_view_mode = "source";
    config.connection_view_mode = "process";
    config.resolve_hostnames = true;
    config.menubar_cpu = true;
    config.menubar_memory = true;
    config.menubar_gpu = true;
    config.menubar_network = true;
    config.keep_running_in_menubar = false;

    store.save(config);
    auto const loaded = store.load();

    require(!loaded.auto_refresh, "auto_refresh did not round-trip");
    require(loaded.refresh_ms == 1750, "refresh_ms did not round-trip");
    require(loaded.ui_scale == 1.25F, "ui_scale did not round-trip");
    require(loaded.window_width == 1710, "window_width did not round-trip");
    require(loaded.window_height == 980, "window_height did not round-trip");
    require(loaded.process_limit == 77, "process_limit did not round-trip");
    require(!loaded.show_kernel_processes, "show_kernel_processes did not round-trip");
    require(!loaded.color_values, "color_values did not round-trip");
    require(loaded.theme == "dark-plus", "theme did not round-trip");
    require(loaded.active_tab == "events", "active_tab did not round-trip");
    require(loaded.process_view_mode == "tree", "process_view_mode did not round-trip");
    require(loaded.startup_view_mode == "source", "startup_view_mode did not round-trip");
    require(loaded.connection_view_mode == "process", "connection_view_mode did not round-trip");
    require(loaded.resolve_hostnames, "resolve_hostnames did not round-trip");
    require(loaded.menubar_cpu, "menubar_cpu did not round-trip");
    require(loaded.menubar_memory, "menubar_memory did not round-trip");
    require(loaded.menubar_gpu, "menubar_gpu did not round-trip");
    require(loaded.menubar_network, "menubar_network did not round-trip");
    require(!loaded.keep_running_in_menubar, "keep_running_in_menubar did not round-trip");

    std::filesystem::remove_all(dir);
}

void load_keeps_defaults_for_malformed_values()
{
    auto const dir = temp_config_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    auto const path = dir / "config.toml";
    {
        std::ofstream out(path);
        out << "refresh_ms = nope\n";
        out << "ui_scale = nope\n";
        out << "window_width = nope\n";
        out << "window_height = nope\n";
        out << "process_limit = also_nope\n";
        out << "active_tab = \"services\"\n";
        out << "show_kernel_processes = false\n";
    }

    auto const loaded = ConfigStore(path).load();
    require(loaded.refresh_ms == AppConfig{}.refresh_ms, "malformed refresh_ms should keep default");
    require(loaded.ui_scale == AppConfig{}.ui_scale, "malformed ui_scale should keep default");
    require(loaded.window_width == AppConfig{}.window_width, "malformed window_width should keep default");
    require(loaded.window_height == AppConfig{}.window_height, "malformed window_height should keep default");
    require(loaded.process_limit == AppConfig{}.process_limit, "malformed process_limit should keep default");
    require(loaded.active_tab == "services", "valid values after malformed values should still load");
    require(!loaded.show_kernel_processes, "valid booleans after malformed values should still load");

    std::filesystem::remove_all(dir);
}

void save_supports_plain_relative_file_path()
{
    auto const path = std::filesystem::path("oit-config-plain-test.toml");
    std::filesystem::remove(path);

    ConfigStore(path).save(AppConfig{});
    require(std::filesystem::exists(path), "save should support a path without parent directory");

    std::filesystem::remove(path);
}

void menu_bar_defaults_are_opt_in()
{
    AppConfig const config;
    require(!config.menubar_cpu, "CPU menu bar widget should default to hidden");
    require(!config.menubar_memory, "memory menu bar widget should default to hidden");
    require(!config.menubar_gpu, "GPU menu bar widget should default to hidden");
    require(!config.menubar_network, "network menu bar widget should default to hidden");
    require(config.keep_running_in_menubar, "menu bar residency should default to enabled");
}

} // namespace

void config_tests(std::vector<Case>& cases)
{
    cases.push_back({"config saves and loads gui preferences", saves_and_loads_gui_preferences});
    cases.push_back({"config keeps defaults for malformed values", load_keeps_defaults_for_malformed_values});
    cases.push_back({"config saves to plain relative file path", save_supports_plain_relative_file_path});
    cases.push_back({"config menu bar defaults are opt in", menu_bar_defaults_are_opt_in});
}

} // namespace lt::test
