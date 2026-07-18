#include "gui/GuiDiskUsage.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <sys/stat.h>
#include <unordered_set>
#include <unistd.h>
#include <utility>

namespace lt
{
namespace
{

constexpr std::size_t kDiskUsageTopItemLimit = 500;
constexpr std::size_t kDiskUsageMaxChildrenPerDirectory = 160;
constexpr int kDiskUsageMaxDepth = 64;

std::string path_display_name(std::filesystem::path const& path)
{
    if (path == path.root_path())
    {
        return path.string();
    }

    auto const filename = path.filename().string();
    return filename.empty() ? path.string() : filename;
}

uint64_t allocated_bytes(const struct stat& status)
{
    if (status.st_blocks > 0)
    {
        return static_cast<uint64_t>(status.st_blocks) * 512ULL;
    }

    return static_cast<uint64_t>(std::max<off_t>(status.st_size, 0));
}

std::string inode_key(const struct stat& status)
{
    return std::to_string(static_cast<unsigned long long>(status.st_dev)) + ":" +
           std::to_string(static_cast<unsigned long long>(status.st_ino));
}

bool compare_usage_items(DiskUsageItem const& lhs, DiskUsageItem const& rhs)
{
    if (lhs.bytes != rhs.bytes)
    {
        return lhs.bytes > rhs.bytes;
    }

    return lhs.path < rhs.path;
}

void trim_top_usage_items(std::vector<DiskUsageItem>& items)
{
    if (items.size() <= kDiskUsageTopItemLimit)
    {
        return;
    }

    std::nth_element(items.begin(),
                     items.begin() + static_cast<std::ptrdiff_t>(kDiskUsageTopItemLimit),
                     items.end(),
                     compare_usage_items);
    items.resize(kDiskUsageTopItemLimit);
}

struct DiskUsageScanContext
{
    DiskUsageResult& result;
    dev_t root_device = 0;
    std::atomic_bool* cancel = nullptr;
    std::unordered_set<std::string> seen_hardlinks;
    uint64_t progress_entries = 0;
};

void record_usage_item(DiskUsageScanContext& context, DiskUsageNode const& node, int depth)
{
    if (depth == 0 || node.bytes == 0)
    {
        return;
    }

    context.result.top_items.push_back(
            DiskUsageItem{node.path, node.bytes, node.file_count, node.dir_count, node.directory});
    if (context.result.top_items.size() > kDiskUsageTopItemLimit * 4)
    {
        trim_top_usage_items(context.result.top_items);
    }
}

bool scan_cancelled(DiskUsageScanContext const& context)
{
    return context.cancel != nullptr && context.cancel->load();
}

std::optional<DiskUsageNode>
scan_usage_node(std::filesystem::path const& path, DiskUsageScanContext& context, int depth)
{
    if (scan_cancelled(context))
    {
        context.result.cancelled = true;
        return std::nullopt;
    }

    if (depth > kDiskUsageMaxDepth)
    {
        ++context.result.skipped_entries;
        return std::nullopt;
    }

    struct stat status{};
    if (lstat(path.c_str(), &status) != 0)
    {
        ++context.result.unreadable_entries;

        DiskUsageNode node;
        node.name = path_display_name(path);
        node.path = path.string();
        node.unreadable = true;
        return node;
    }

    if (status.st_dev != context.root_device)
    {
        ++context.result.skipped_entries;
        return std::nullopt;
    }

    ++context.result.scanned_entries;
    ++context.progress_entries;

    DiskUsageNode node;
    node.name = path_display_name(path);
    node.path = path.string();
    node.directory = S_ISDIR(status.st_mode) && !S_ISLNK(status.st_mode);
    node.bytes = allocated_bytes(status);
    node.file_count = node.directory ? 0 : 1;
    node.dir_count = node.directory ? 1 : 0;

    if (!node.directory)
    {
        if (S_ISREG(status.st_mode) && status.st_nlink > 1)
        {
            auto const insert_result = context.seen_hardlinks.insert(inode_key(status));
            if (!insert_result.second)
            {
                node.bytes = 0;
            }
        }

        record_usage_item(context, node, depth);
        return node;
    }

    if (depth >= kDiskUsageMaxDepth)
    {
        node.truncated = true;
        ++context.result.skipped_entries;
        record_usage_item(context, node, depth);
        return node;
    }

    std::error_code error;
    std::vector<DiskUsageNode> children;
    for (std::filesystem::directory_iterator it(
                 path, std::filesystem::directory_options::skip_permission_denied, error);
         !error && it != std::filesystem::directory_iterator();
         it.increment(error))
    {
        if (scan_cancelled(context))
        {
            context.result.cancelled = true;
            break;
        }

        if (auto child = scan_usage_node(it->path(), context, depth + 1))
        {
            node.bytes += child->bytes;
            node.file_count += child->file_count;
            node.dir_count += child->dir_count;
            if (child->bytes > 0 || child->unreadable)
            {
                children.push_back(std::move(*child));
            }
        }
    }

    if (error)
    {
        node.unreadable = true;
        ++context.result.unreadable_entries;
    }

    std::stable_sort(children.begin(), children.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.bytes != rhs.bytes)
        {
            return lhs.bytes > rhs.bytes;
        }

        return lhs.name < rhs.name;
    });

    if (children.size() > kDiskUsageMaxChildrenPerDirectory)
    {
        node.hidden_children = children.size() - kDiskUsageMaxChildrenPerDirectory;
        children.resize(kDiskUsageMaxChildrenPerDirectory);
        node.truncated = true;
    }

    node.children = std::move(children);
    record_usage_item(context, node, depth);
    return node;
}

} // namespace

DiskUsageResult scan_disk_usage(std::string const& mount_point, std::atomic_bool* cancel)
{
    DiskUsageResult result;
    result.mount_point = mount_point;
    auto const started = std::chrono::steady_clock::now();

    std::filesystem::path const root_path(mount_point);
    struct stat root_status{};
    if (lstat(root_path.c_str(), &root_status) != 0 || !S_ISDIR(root_status.st_mode))
    {
        result.ok = false;
        result.message = "mount path is not readable: " + mount_point;
        return result;
    }

    DiskUsageScanContext context{result, root_status.st_dev, cancel, {}, 0};
    if (auto root = scan_usage_node(root_path, context, 0))
    {
        result.root = std::move(*root);
    }

    trim_top_usage_items(result.top_items);
    std::stable_sort(result.top_items.begin(), result.top_items.end(), compare_usage_items);
    result.elapsed_seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    result.ok = !result.root.path.empty() && !result.cancelled;
    if (result.cancelled)
    {
        result.message = "analysis cancelled for " + mount_point;
    }
    else if (result.ok)
    {
        result.message = "analysis completed for " + mount_point;
    }
    else if (result.message.empty())
    {
        result.message = "analysis failed for " + mount_point;
    }

    return result;
}

DiskUsageWorker::~DiskUsageWorker()
{
    stop();
}

void DiskUsageWorker::start()
{
    {
        std::lock_guard lock(mutex_);
        if (running_)
        {
            return;
        }

        running_ = true;
        cancel_.store(false);
    }

    worker_ = std::thread(&DiskUsageWorker::run_loop, this);
}

void DiskUsageWorker::stop()
{
    {
        std::lock_guard lock(mutex_);
        if (!running_)
        {
            return;
        }

        running_ = false;
        cancel_.store(true);
    }

    cv_.notify_all();
    if (worker_.joinable())
    {
        worker_.join();
    }
}

void DiskUsageWorker::request(std::string mount_point)
{
    {
        std::lock_guard lock(mutex_);
        requested_mount_ = std::move(mount_point);
        last_error_.clear();
    }

    cv_.notify_all();
}

bool DiskUsageWorker::try_consume(DiskUsageResult& out, uint64_t& seen_generation)
{
    std::lock_guard lock(mutex_);
    if (!has_result_ || generation_ == seen_generation)
    {
        return false;
    }

    out = latest_;
    seen_generation = generation_;
    return true;
}

DiskUsageWorkerStatus DiskUsageWorker::status() const
{
    std::lock_guard lock(mutex_);
    return DiskUsageWorkerStatus{scanning_, scanning_mount_, has_result_, generation_, progress_entries_, last_error_};
}

void DiskUsageWorker::run_loop()
{
    while (true)
    {
        std::string mount_point;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, [this] { return !running_ || requested_mount_.has_value(); });
            if (!running_)
            {
                break;
            }

            mount_point = std::move(*requested_mount_);
            requested_mount_.reset();
            scanning_ = true;
            scanning_mount_ = mount_point;
            progress_entries_ = 0;
            cancel_.store(false);
        }

        DiskUsageResult result;
        try
        {
            result = scan_disk_usage(mount_point, &cancel_);
        }
        catch (std::exception const& error)
        {
            result.mount_point = mount_point;
            result.ok = false;
            result.message = error.what();
        }
        catch (...)
        {
            result.mount_point = mount_point;
            result.ok = false;
            result.message = "unknown disk usage analysis error";
        }

        {
            std::lock_guard lock(mutex_);
            latest_ = std::move(result);
            progress_entries_ = latest_.scanned_entries;
            last_error_ = latest_.ok ? std::string{} : latest_.message;
            has_result_ = true;
            scanning_ = false;
            scanning_mount_.reset();
            ++generation_;
        }
    }
}

} // namespace lt
