#include "Test.hpp"
#include "gui/GuiDiskUsage.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace lt::test
{
namespace
{

std::filesystem::path temp_disk_usage_dir()
{
    return std::filesystem::temp_directory_path() / ("oit-disk-usage-test-" + std::to_string(::getpid()));
}

void scan_disk_usage_counts_regular_files()
{
    auto const dir = temp_disk_usage_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "nested");

    {
        std::ofstream out(dir / "alpha.bin", std::ios::binary);
        out << std::string(64, 'a');
    }
    {
        std::ofstream out(dir / "nested" / "beta.bin", std::ios::binary);
        out << std::string(128, 'b');
    }

    std::atomic_bool cancel{false};
    auto const result = scan_disk_usage(dir.string(), &cancel);

    require(result.ok, "disk usage scan should succeed");
    require(!result.cancelled, "disk usage scan should not be cancelled");
    require(result.root.directory, "root should be a directory");
    require(result.root.file_count == 2, "file count mismatch");
    require(result.root.dir_count == 2, "directory count mismatch");
    require(result.scanned_entries >= 3, "scanned entries should include root and children");
    require(!result.top_items.empty(), "top usage list should not be empty");

    std::filesystem::remove_all(dir);
}

void scan_disk_usage_rejects_missing_path()
{
    std::atomic_bool cancel{false};
    auto const result = scan_disk_usage((temp_disk_usage_dir() / "missing").string(), &cancel);

    require(!result.ok, "missing path should fail");
    require(!result.message.empty(), "missing path should report a message");
}

} // namespace

void gui_disk_usage_tests(std::vector<Case>& cases)
{
    cases.push_back({"gui disk usage scans files", scan_disk_usage_counts_regular_files});
    cases.push_back({"gui disk usage rejects missing path", scan_disk_usage_rejects_missing_path});
}

} // namespace lt::test
