#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace lt
{

struct AppConfig
{
    bool auto_refresh = true;
    int refresh_ms = 1000;
    float ui_scale = 1.15F;
    int window_width = 1400;
    int window_height = 900;
    std::size_t process_limit = 30;
    bool show_kernel_processes = true;
    bool color_values = true;
    std::string theme = "dark";
    std::string active_tab = "processes";
    std::string process_view_mode = "table";
    std::string startup_view_mode = "table";
    std::string connection_view_mode = "table";
    bool resolve_hostnames = false;
    bool menubar_cpu = false;
    bool menubar_memory = false;
    bool menubar_gpu = false;
    bool menubar_network = false;
    bool keep_running_in_menubar = true;
    std::vector<std::string> visible_process_columns;
};

class ConfigStore
{
public:
    explicit ConfigStore(std::filesystem::path path = default_config_path());

    [[nodiscard]] AppConfig load() const;
    void save(AppConfig const& config) const;

    [[nodiscard]] std::filesystem::path const& path() const { return path_; }

    static std::filesystem::path default_config_path();

private:
    std::filesystem::path path_;
};

} // namespace lt
