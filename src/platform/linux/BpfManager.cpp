#include "platform/linux/BpfManager.hpp"

#ifdef OIT_HAVE_LIBBPF
    #include <bpf/bpf.h>
    #include <bpf/libbpf.h>
#endif

#ifdef OIT_HAVE_BPF_SKELETONS
    #include "disk_io.skel.h"
    #include "net_io.skel.h"
    #include "proc_events.skel.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

namespace lt
{
namespace
{

constexpr std::size_t kMaxPendingProcessEvents = 4096;
constexpr std::size_t kTaskCommLen = 16;
constexpr std::size_t kFilenameLen = 256;

enum ProcEventKind : uint32_t
{
    proc_event_exec = 1,
    proc_event_fork = 2,
    proc_event_exit = 3,
};

struct ProcEventRecord
{
    uint64_t timestamp_ns = 0;
    uint32_t kind = 0;
    uint32_t pid = 0;
    uint32_t ppid = 0;
    int32_t exit_code = 0;
    char comm[kTaskCommLen]{};
    char filename[kFilenameLen]{};
};

struct NetCountersRecord
{
    uint64_t rx_bytes = 0;
    uint64_t tx_bytes = 0;
};

struct DiskCountersRecord
{
    uint64_t read_bytes = 0;
    uint64_t write_bytes = 0;
};

uint64_t rate_per_second(uint64_t current, uint64_t previous, std::chrono::duration<double> elapsed)
{
    if (current < previous || elapsed.count() <= 0.0)
    {
        return 0;
    }
    return static_cast<uint64_t>(std::llround(static_cast<double>(current - previous) / elapsed.count()));
}

std::string fixed_string(char const* value, std::size_t max_size)
{
    auto const* end = static_cast<char const*>(std::memchr(value, '\0', max_size));
    if (end == nullptr)
    {
        return std::string(value, max_size);
    }
    return std::string(value, static_cast<std::size_t>(end - value));
}

std::string process_event_kind(uint32_t kind)
{
    switch (kind)
    {
        case proc_event_exec:
            return "exec";
        case proc_event_fork:
            return "fork";
        case proc_event_exit:
            return "exit";
        default:
            return "unknown";
    }
}

std::string process_event_command(ProcEventRecord const& record)
{
    auto const filename = fixed_string(record.filename, sizeof(record.filename));
    if (!filename.empty())
    {
        return filename;
    }
    return fixed_string(record.comm, sizeof(record.comm));
}

std::string libbpf_version_label()
{
#ifdef OIT_HAVE_LIBBPF
    return std::string("libbpf ") + libbpf_version_string();
#else
    return "libbpf";
#endif
}

std::string join_names(std::vector<std::string> const& names)
{
    std::ostringstream out;
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        if (i > 0)
        {
            out << ", ";
        }
        out << names[i];
    }
    return out.str();
}

} // namespace

BpfManager::~BpfManager()
{
    unload();
}

bool BpfManager::load()
{
    unload();

#ifdef OIT_HAVE_LIBBPF
    available_ = true;
    privileged_ = geteuid() == 0;
    loaded_ = false;
    previous_counters_.clear();
    collectors_ = {"proc_events: skeleton pending", "net_io: skeleton pending", "disk_io: skeleton pending"};

    #ifdef OIT_HAVE_BPF_SKELETONS
    collectors_ = {"proc_events: available", "net_io: available", "disk_io: available"};
    status_ = libbpf_version_label() + " available; ";
    if (!privileged_)
    {
        status_ += "root/CAP_BPF required before loading collectors";
        return loaded_;
    }

    std::vector<std::string> loaded_collectors;
    if (load_proc_events())
    {
        loaded_collectors.push_back("proc_events");
    }
    if (load_net_io())
    {
        loaded_collectors.push_back("net_io");
    }
    if (load_disk_io())
    {
        loaded_collectors.push_back("disk_io");
    }

    loaded_ = !loaded_collectors.empty();
    if (loaded_)
    {
        status_ = libbpf_version_label() + " loaded " + join_names(loaded_collectors);
    }
    else
    {
        status_ = libbpf_version_label() + " available; no eBPF collectors loaded";
    }
    return loaded_;
    #else
    status_ = libbpf_version_label() + " available; collector skeletons are not generated in this build";
    if (!privileged_)
    {
        status_ = libbpf_version_label() + " available; root/CAP_BPF required before loading collectors";
    }
    #endif
#else
    available_ = false;
    privileged_ = geteuid() == 0;
    loaded_ = false;
    previous_counters_.clear();
    collectors_ = {"proc_events: libbpf unavailable", "net_io: libbpf unavailable", "disk_io: libbpf unavailable"};
    status_ = "libbpf not available in this build";
#endif
    return loaded_;
}

#ifdef OIT_HAVE_BPF_SKELETONS
bool BpfManager::load_proc_events()
{
    proc_events_ = proc_events_bpf__open();
    if (proc_events_ == nullptr || libbpf_get_error(proc_events_) != 0)
    {
        proc_events_ = nullptr;
        collectors_[0] = "proc_events: open failed";
        return false;
    }

    int rc = proc_events_bpf__load(proc_events_);
    if (rc != 0)
    {
        collectors_[0] = "proc_events: load failed";
        unload_proc_events();
        return false;
    }

    rc = proc_events_bpf__attach(proc_events_);
    if (rc != 0)
    {
        collectors_[0] = "proc_events: attach failed";
        unload_proc_events();
        return false;
    }

    proc_events_ring_buffer_ = ring_buffer__new(
            bpf_map__fd(proc_events_->maps.proc_events), &BpfManager::handle_proc_event, this, nullptr);
    if (proc_events_ring_buffer_ == nullptr || libbpf_get_error(proc_events_ring_buffer_) != 0)
    {
        proc_events_ring_buffer_ = nullptr;
        collectors_[0] = "proc_events: ring buffer failed";
        unload_proc_events();
        return false;
    }

    collectors_[0] = "proc_events: loaded";
    return true;
}

bool BpfManager::load_net_io()
{
    net_io_ = net_io_bpf__open();
    if (net_io_ == nullptr || libbpf_get_error(net_io_) != 0)
    {
        net_io_ = nullptr;
        collectors_[1] = "net_io: open failed";
        return false;
    }

    int rc = net_io_bpf__load(net_io_);
    if (rc != 0)
    {
        collectors_[1] = "net_io: load failed";
        unload_net_io();
        return false;
    }

    rc = net_io_bpf__attach(net_io_);
    if (rc != 0)
    {
        collectors_[1] = "net_io: attach failed";
        unload_net_io();
        return false;
    }

    collectors_[1] = "net_io: loaded";
    return true;
}

bool BpfManager::load_disk_io()
{
    disk_io_ = disk_io_bpf__open();
    if (disk_io_ == nullptr || libbpf_get_error(disk_io_) != 0)
    {
        disk_io_ = nullptr;
        collectors_[2] = "disk_io: open failed";
        return false;
    }

    int rc = disk_io_bpf__load(disk_io_);
    if (rc != 0)
    {
        collectors_[2] = "disk_io: load failed";
        unload_disk_io();
        return false;
    }

    rc = disk_io_bpf__attach(disk_io_);
    if (rc != 0)
    {
        collectors_[2] = "disk_io: attach failed";
        unload_disk_io();
        return false;
    }

    collectors_[2] = "disk_io: loaded";
    return true;
}

void BpfManager::unload_proc_events()
{
    if (proc_events_ring_buffer_ != nullptr)
    {
        ring_buffer__free(proc_events_ring_buffer_);
        proc_events_ring_buffer_ = nullptr;
    }
    if (proc_events_ != nullptr)
    {
        proc_events_bpf__destroy(proc_events_);
        proc_events_ = nullptr;
    }
}

void BpfManager::unload_net_io()
{
    if (net_io_ != nullptr)
    {
        net_io_bpf__destroy(net_io_);
        net_io_ = nullptr;
    }
}

void BpfManager::unload_disk_io()
{
    if (disk_io_ != nullptr)
    {
        disk_io_bpf__destroy(disk_io_);
        disk_io_ = nullptr;
    }
}
#endif

void BpfManager::unload()
{
#ifdef OIT_HAVE_BPF_SKELETONS
    unload_proc_events();
    unload_net_io();
    unload_disk_io();
#endif
    loaded_ = false;
    previous_counters_.clear();
}

BpfRuntimeStatus BpfManager::runtime_status() const
{
    return BpfRuntimeStatus{available_, loaded_, privileged_, status_, collectors_};
}

std::optional<ProcessIoDelta> BpfManager::read_process_io(Pid pid)
{
#ifdef OIT_HAVE_BPF_SKELETONS
    if ((net_io_ == nullptr && disk_io_ == nullptr) || pid <= 0)
    {
        return std::nullopt;
    }

    uint32_t const key = static_cast<uint32_t>(pid);
    NetCountersRecord current_net{};
    DiskCountersRecord current_disk{};
    bool const has_net =
            net_io_ != nullptr && bpf_map_lookup_elem(bpf_map__fd(net_io_->maps.net_counters), &key, &current_net) == 0;
    bool const has_disk = disk_io_ != nullptr &&
                          bpf_map_lookup_elem(bpf_map__fd(disk_io_->maps.disk_counters), &key, &current_disk) == 0;
    if (!has_net && !has_disk)
    {
        return std::nullopt;
    }

    auto const now = std::chrono::steady_clock::now();
    ProcessIoDelta delta;
    delta.pid = pid;
    delta.has_network = has_net;
    delta.has_disk = has_disk;

    PreviousCounters next;
    if (auto const previous = previous_counters_.find(pid); previous != previous_counters_.end())
    {
        next = previous->second;
        auto const elapsed = std::chrono::duration<double>(now - previous->second.at);
        if (has_net && previous->second.has_net)
        {
            delta.rx_bytes_per_sec = rate_per_second(current_net.rx_bytes, previous->second.net.rx_bytes, elapsed);
            delta.tx_bytes_per_sec = rate_per_second(current_net.tx_bytes, previous->second.net.tx_bytes, elapsed);
        }
        if (has_disk && previous->second.has_disk)
        {
            delta.disk_read_bytes_per_sec =
                    rate_per_second(current_disk.read_bytes, previous->second.disk.read_bytes, elapsed);
            delta.disk_write_bytes_per_sec =
                    rate_per_second(current_disk.write_bytes, previous->second.disk.write_bytes, elapsed);
        }
    }

    if (has_net)
    {
        next.has_net = true;
        next.net = NetCounters{current_net.rx_bytes, current_net.tx_bytes};
    }
    if (has_disk)
    {
        next.has_disk = true;
        next.disk = DiskCounters{current_disk.read_bytes, current_disk.write_bytes};
    }
    next.at = now;
    previous_counters_[pid] = next;
    return delta;
#else
    (void)pid;
    return std::nullopt;
#endif
}

std::vector<ProcessEvent> BpfManager::drain_events()
{
#ifdef OIT_HAVE_BPF_SKELETONS
    if (proc_events_ring_buffer_ != nullptr)
    {
        int const rc = ring_buffer__poll(proc_events_ring_buffer_, 0);
        if (rc < 0)
        {
            status_ = "proc_events ring buffer poll failed";
        }
    }
#endif

    std::vector<ProcessEvent> events;
    {
        std::scoped_lock lock(events_mutex_);
        events.swap(pending_events_);
    }
    return events;
}

#ifdef OIT_HAVE_BPF_SKELETONS
int BpfManager::handle_proc_event(void* ctx, void* data, std::size_t size)
{
    if (ctx == nullptr || data == nullptr || size < sizeof(ProcEventRecord))
    {
        return 0;
    }

    auto const& record = *static_cast<ProcEventRecord const*>(data);
    auto* self = static_cast<BpfManager*>(ctx);

    ProcessEvent event;
    event.timestamp_ns = record.timestamp_ns;
    event.pid = static_cast<Pid>(record.pid);
    event.ppid = static_cast<Pid>(record.ppid);
    event.exit_code = record.exit_code;
    event.kind = process_event_kind(record.kind);
    event.command = process_event_command(record);

    std::scoped_lock lock(self->events_mutex_);
    self->pending_events_.push_back(std::move(event));
    if (self->pending_events_.size() > kMaxPendingProcessEvents)
    {
        self->pending_events_.erase(
                self->pending_events_.begin(),
                self->pending_events_.begin() +
                        static_cast<std::ptrdiff_t>(self->pending_events_.size() - kMaxPendingProcessEvents));
    }
    return 0;
}
#endif

} // namespace lt
