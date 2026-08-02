#include "Test.hpp"
#include "gui/GuiDiskUsage.hpp"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>
#include <vector>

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

void scan_disk_usage_reports_progress_phases()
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
    std::vector<DiskUsageProgress> progress;
    auto const result = scan_disk_usage(dir.string(), &cancel, [&](DiskUsageProgress const& update) {
        progress.push_back(update);
    });

    require(result.ok, "progress scan should succeed");
    require(!progress.empty(), "progress scan should emit updates");
    require(progress.front().phase == DiskUsageProgressPhase::indexing,
            "progress should begin by indexing the scope");

    auto const analyzing = std::find_if(progress.begin(), progress.end(), [](DiskUsageProgress const& update) {
        return update.phase == DiskUsageProgressPhase::analyzing;
    });
    require(analyzing != progress.end(), "progress should enter the analyzing phase");
    require(analyzing->total_entries >= 3, "analysis should publish the indexed entry total");

    auto const& final = progress.back();
    require(final.phase == DiskUsageProgressPhase::finalizing, "progress should finish by finalizing results");
    require(final.processed_entries == final.total_entries,
            "stable test tree should process every indexed entry");

    std::filesystem::remove_all(dir);
}

void scan_disk_usage_can_cancel_during_indexing()
{
    auto const dir = temp_disk_usage_dir();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "nested");

    for (int index = 0; index < 8; ++index)
    {
        std::ofstream out(dir / "nested" / ("file-" + std::to_string(index)), std::ios::binary);
        out << std::string(32, 'x');
    }

    std::atomic_bool cancel{false};
    auto const result = scan_disk_usage(dir.string(), &cancel, [&](DiskUsageProgress const& update) {
        if (update.phase == DiskUsageProgressPhase::indexing)
        {
            cancel.store(true);
        }
    });

    require(result.cancelled, "indexing cancellation should cancel the analysis");
    require(!result.ok, "cancelled analysis should not report success");

    std::filesystem::remove_all(dir);
}

} // namespace

void gui_disk_usage_tests(std::vector<Case>& cases)
{
    cases.push_back({"gui disk usage scans files", scan_disk_usage_counts_regular_files});
    cases.push_back({"gui disk usage rejects missing path", scan_disk_usage_rejects_missing_path});
    cases.push_back({"gui disk usage reports progress phases", scan_disk_usage_reports_progress_phases});
    cases.push_back({"gui disk usage cancels during indexing", scan_disk_usage_can_cancel_during_indexing});
}

} // namespace lt::test
