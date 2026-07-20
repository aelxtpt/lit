#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lt
{

using Pid = int32_t;
using Tid = int64_t;
using UnitName = std::string;

struct ActionResult
{
    bool ok = false;
    std::string message;
};

struct ThreadInfo
{
    Tid tid = 0;
    std::string name;
    std::string state;
    double cpu_percent = 0.0;
    int priority = 0;
    int nice = 0;
};

struct FileDescriptorInfo
{
    int fd = -1;
    std::string target;
    std::string kind;
};

struct MemoryMapInfo
{
    uint64_t start = 0;
    uint64_t end = 0;
    std::string permissions;
    uint64_t offset = 0;
    std::string device;
    uint64_t inode = 0;
    std::string path;
};

struct CredentialsInfo
{
    uint32_t real_uid = 0;
    uint32_t effective_uid = 0;
    uint32_t saved_uid = 0;
    uint32_t fs_uid = 0;
    uint32_t real_gid = 0;
    uint32_t effective_gid = 0;
    uint32_t saved_gid = 0;
    uint32_t fs_gid = 0;
    std::string capabilities_effective;
    std::string capabilities_permitted;
    std::string seccomp;
    std::string no_new_privs;
};

struct NamespaceInfo
{
    std::map<std::string, std::string> links;
};

struct CgroupInfo
{
    std::vector<std::string> entries;
};

struct ProcessInfo
{
    Pid pid = 0;
    Pid ppid = 0;
    std::string name;
    std::string command;
    std::string user;
    std::string exe_path;
    std::string cwd;
    std::string state;
    uint64_t start_time_ticks = 0;
    uint64_t total_cpu_ticks = 0;
    uint64_t rss_bytes = 0;
    uint64_t vms_bytes = 0;
    uint64_t swap_bytes = 0;
    uint64_t read_bytes = 0;
    uint64_t write_bytes = 0;
    uint64_t fd_count = 0;
    uint32_t uid = 0;
    uint32_t gid = 0;
    int priority = 0;
    int nice = 0;
    int thread_count = 0;
    int last_cpu = -1;
    bool is_kernel_thread = false;
};

struct ProcessMetrics
{
    double cpu_percent = 0.0;
    uint64_t rss_bytes = 0;
    uint64_t vms_bytes = 0;
    uint64_t read_bytes_per_sec = 0;
    uint64_t write_bytes_per_sec = 0;
    uint64_t rx_bytes_per_sec = 0;
    uint64_t tx_bytes_per_sec = 0;
    double gpu_percent = 0.0;
    uint64_t vram_bytes = 0;
    double severity_score = 0.0;
};

struct ProcessRow
{
    ProcessInfo info;
    ProcessMetrics metrics;
};

struct SocketInfo
{
    std::string protocol;
    std::string local_address;
    uint16_t local_port = 0;
    std::string remote_address;
    uint16_t remote_port = 0;
    std::string state;
    uint64_t inode = 0;
    uint64_t rx_bytes_per_sec = 0;
    uint64_t tx_bytes_per_sec = 0;
    uint32_t uid = 0;
    std::optional<Pid> pid;
    std::string process_name;
};

struct ProcessDetails
{
    ProcessInfo info;
    std::optional<ProcessInfo> parent;
    std::vector<ProcessInfo> children;
    std::vector<ThreadInfo> threads;
    std::vector<FileDescriptorInfo> fds;
    std::vector<MemoryMapInfo> maps;
    std::vector<SocketInfo> sockets;
    std::map<std::string, std::string> environment;
    CredentialsInfo credentials;
    NamespaceInfo namespaces;
    CgroupInfo cgroup;
};

struct CpuCoreSample
{
    std::string id;
    uint64_t user = 0;
    uint64_t nice = 0;
    uint64_t system = 0;
    uint64_t idle = 0;
    uint64_t iowait = 0;
    uint64_t irq = 0;
    uint64_t softirq = 0;
    uint64_t steal = 0;
    double usage_percent = 0.0;
};

struct MemorySample
{
    uint64_t total_bytes = 0;
    uint64_t available_bytes = 0;
    uint64_t free_bytes = 0;
    uint64_t buffers_bytes = 0;
    uint64_t cached_bytes = 0;
    uint64_t swap_total_bytes = 0;
    uint64_t swap_free_bytes = 0;
    double pressure_some_avg10 = 0.0;
    double pressure_full_avg10 = 0.0;
};

struct DiskSample
{
    int major = 0;
    int minor = 0;
    std::string name;
    uint64_t reads_completed = 0;
    uint64_t reads_merged = 0;
    uint64_t writes_completed = 0;
    uint64_t writes_merged = 0;
    uint64_t sectors_read = 0;
    uint64_t sectors_written = 0;
    uint64_t read_ms = 0;
    uint64_t write_ms = 0;
    uint64_t in_flight = 0;
    uint64_t io_ms = 0;
    uint64_t weighted_io_ms = 0;
    uint64_t size_bytes = 0;
    uint64_t logical_block_size = 0;
    uint64_t physical_block_size = 0;
    uint64_t read_bytes_per_sec = 0;
    uint64_t write_bytes_per_sec = 0;
    double read_iops = 0.0;
    double write_iops = 0.0;
    double utilization_percent = 0.0;
    double avg_read_latency_ms = 0.0;
    double avg_write_latency_ms = 0.0;
    double avg_queue_depth = 0.0;
    bool rotational = false;
    bool removable = false;
    bool partition = false;
    std::string model;
    std::string vendor;
    std::string scheduler;
};

struct MountSample
{
    std::string source;
    std::string mount_point;
    std::string filesystem;
    std::string options;
    uint64_t total_bytes = 0;
    uint64_t used_bytes = 0;
    uint64_t available_bytes = 0;
    double used_percent = 0.0;
};

struct NetworkInterfaceSample
{
    std::string name;
    uint64_t rx_bytes = 0;
    uint64_t tx_bytes = 0;
    uint64_t rx_packets = 0;
    uint64_t tx_packets = 0;
    bool up = false;
};

struct SensorSample
{
    std::string chip;
    std::string label;
    double value = 0.0;
    std::string unit;
};

struct GpuSample
{
    std::string card;
    std::string vendor;
    std::string device;
    std::string driver;
    double usage_percent = 0.0;
    bool usage_available = false;
    uint64_t vram_used_bytes = 0;
    uint64_t vram_total_bytes = 0;
};

struct PerformanceSnapshot
{
    std::vector<CpuCoreSample> cpus;
    MemorySample memory;
    std::vector<DiskSample> disks;
    std::vector<MountSample> mounts;
    std::vector<NetworkInterfaceSample> networks;
    std::vector<SensorSample> sensors;
    std::vector<GpuSample> gpus;
    double load1 = 0.0;
    double load5 = 0.0;
    double load15 = 0.0;
    std::string kernel_release;
    std::string distro;
    std::chrono::seconds uptime{0};
};

struct BpfRuntimeStatus
{
    bool available = false;
    bool loaded = false;
    bool privileged = false;
    std::string status = "eBPF status has not been sampled yet";
    std::vector<std::string> collectors;
};

struct ProcessEvent
{
    uint64_t timestamp_ns = 0;
    Pid pid = 0;
    Pid ppid = 0;
    int32_t exit_code = 0;
    std::string kind;
    std::string command;
};

struct ServiceUnit
{
    UnitName name;
    std::string scope = "system";
    std::string load_state;
    std::string active_state;
    std::string sub_state;
    std::string description;
    std::string kind;
};

struct ServiceDetails
{
    UnitName name;
    std::string scope = "system";
    std::string description;
    std::string load_state;
    std::string active_state;
    std::string sub_state;
    std::string unit_file_state;
    std::string fragment_path;
    std::string main_pid;
    std::string exec_main_status;
    std::string memory_current;
    std::string cpu_usage_nsec;
    std::string invocation_id;
    std::string source_path;
    std::string drop_in_paths;
    std::vector<std::string> wants;
    std::vector<std::string> requires_units;
    std::vector<std::string> after;
    std::vector<std::string> before;
    std::vector<std::string> status_lines;
    std::vector<std::string> journal_lines;
    std::vector<std::string> unit_file_lines;
};

struct StartupEntry
{
    std::string name;
    std::string source;
    std::string kind;
    std::string path;
    std::string command;
    std::string icon;
    bool enabled = true;
    bool hidden = false;
    bool duplicate = false;
    std::vector<std::string> duplicate_paths;
};

} // namespace lt
