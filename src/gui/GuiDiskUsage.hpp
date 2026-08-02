#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace lt
{

struct DiskUsageNode
{
    std::string name;
    std::string path;
    uint64_t bytes = 0;
    uint64_t file_count = 0;
    uint64_t dir_count = 0;
    std::size_t hidden_children = 0;
    bool directory = false;
    bool unreadable = false;
    bool truncated = false;
    std::vector<DiskUsageNode> children;
};

struct DiskUsageItem
{
    std::string path;
    uint64_t bytes = 0;
    uint64_t file_count = 0;
    uint64_t dir_count = 0;
    bool directory = false;
};

struct DiskUsageResult
{
    std::string mount_point;
    DiskUsageNode root;
    std::vector<DiskUsageItem> top_items;
    uint64_t scanned_entries = 0;
    uint64_t skipped_entries = 0;
    uint64_t unreadable_entries = 0;
    double elapsed_seconds = 0.0;
    bool ok = false;
    bool cancelled = false;
    std::string message;
};

enum class DiskUsageProgressPhase
{
    idle,
    indexing,
    analyzing,
    finalizing,
};

struct DiskUsageProgress
{
    DiskUsageProgressPhase phase = DiskUsageProgressPhase::idle;
    std::string current_path;
    uint64_t processed_entries = 0;
    uint64_t total_entries = 0;
};

using DiskUsageProgressCallback = std::function<void(DiskUsageProgress const&)>;

struct DiskUsageWorkerStatus
{
    bool running = false;
    std::optional<std::string> mount_point;
    bool has_result = false;
    uint64_t generation = 0;
    DiskUsageProgress progress;
    bool cancel_requested = false;
    std::string last_error;
};

[[nodiscard]] DiskUsageResult scan_disk_usage(std::string const& mount_point,
                                              std::atomic_bool* cancel,
                                              DiskUsageProgressCallback progress_callback = {});

class DiskUsageWorker
{
public:
    ~DiskUsageWorker();

    void start();
    void stop();
    void request(std::string mount_point);
    void cancel();

    [[nodiscard]] bool try_consume(DiskUsageResult& out, uint64_t& seen_generation);
    [[nodiscard]] DiskUsageWorkerStatus status() const;

private:
    void run_loop();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::optional<std::string> requested_mount_;
    std::optional<std::string> scanning_mount_;
    DiskUsageResult latest_;
    DiskUsageProgress progress_;
    std::atomic_bool cancel_{false};
    uint64_t generation_ = 0;
    bool running_ = false;
    bool scanning_ = false;
    bool has_result_ = false;
    std::string last_error_;
};

} // namespace lt
