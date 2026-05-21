#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace lt
{

class StartupProvider
{
public:
    using LinesRunner = std::function<std::vector<std::string>(std::string const&)>;
    using FileLinesReader = std::function<std::vector<std::string>(std::filesystem::path const&)>;

    explicit StartupProvider(std::filesystem::path home = {});
    StartupProvider(std::filesystem::path home,
                    std::filesystem::path system_autostart_dir,
                    std::vector<std::filesystem::path> cron_paths,
                    LinesRunner lines_runner,
                    FileLinesReader file_lines_reader);
    [[nodiscard]] std::vector<StartupEntry> list_entries() const;

private:
    [[nodiscard]] std::vector<StartupEntry> read_autostart_dir(std::filesystem::path const& path,
                                                               std::string const& source) const;
    [[nodiscard]] std::vector<StartupEntry> read_enabled_unit_files() const;
    [[nodiscard]] std::vector<StartupEntry> read_reboot_cron() const;

    std::filesystem::path home_;
    std::filesystem::path system_autostart_dir_;
    std::vector<std::filesystem::path> cron_paths_;
    LinesRunner lines_runner_;
    FileLinesReader file_lines_reader_;
};

} // namespace lt
