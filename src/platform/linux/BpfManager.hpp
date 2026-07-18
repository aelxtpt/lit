#pragma once

#include "model/Types.hpp"

#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct disk_io_bpf;
struct net_io_bpf;
struct proc_events_bpf;
struct ring_buffer;

namespace lt
{

struct ProcessIoDelta
{
    Pid pid = 0;
    bool has_network = false;
    bool has_disk = false;
    uint64_t rx_bytes_per_sec = 0;
    uint64_t tx_bytes_per_sec = 0;
    uint64_t disk_read_bytes_per_sec = 0;
    uint64_t disk_write_bytes_per_sec = 0;
};

class BpfManager
{
public:
    BpfManager() = default;
    ~BpfManager();

    BpfManager(BpfManager const&) = delete;
    BpfManager& operator=(BpfManager const&) = delete;

    [[nodiscard]] bool load();
    void unload();

    [[nodiscard]] bool loaded() const { return loaded_; }

    [[nodiscard]] std::string status() const { return status_; }

    [[nodiscard]] BpfRuntimeStatus runtime_status() const;
    [[nodiscard]] std::optional<ProcessIoDelta> read_process_io(Pid pid);
    [[nodiscard]] std::vector<ProcessEvent> drain_events();

private:
    struct NetCounters
    {
        uint64_t rx_bytes = 0;
        uint64_t tx_bytes = 0;
    };

    struct DiskCounters
    {
        uint64_t read_bytes = 0;
        uint64_t write_bytes = 0;
    };

    struct PreviousCounters
    {
        bool has_net = false;
        bool has_disk = false;
        NetCounters net;
        DiskCounters disk;
        std::chrono::steady_clock::time_point at;
    };

    bool available_ = false;
    bool loaded_ = false;
    bool privileged_ = false;
    std::string status_ = "libbpf not available in this build";
    std::vector<std::string> collectors_;
    std::unordered_map<Pid, PreviousCounters> previous_counters_;
    std::mutex events_mutex_;
    std::vector<ProcessEvent> pending_events_;
#ifdef OIT_HAVE_BPF_SKELETONS
    proc_events_bpf* proc_events_ = nullptr;
    net_io_bpf* net_io_ = nullptr;
    disk_io_bpf* disk_io_ = nullptr;
    ring_buffer* proc_events_ring_buffer_ = nullptr;
    bool load_proc_events();
    bool load_net_io();
    bool load_disk_io();
    void unload_proc_events();
    void unload_net_io();
    void unload_disk_io();
    static int handle_proc_event(void* ctx, void* data, std::size_t size);
#endif
};

} // namespace lt
