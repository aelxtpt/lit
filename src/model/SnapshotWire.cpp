#include "model/SnapshotWire.hpp"

#include <charconv>
#include <cstdlib>
#include <limits>
#include <ostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace lt
{
namespace
{

constexpr std::string_view wire_header = "OIT-SNAPSHOT-V1";

std::string escape_field(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    for (char const c : value)
    {
        switch (c)
        {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
                break;
        }
    }
    return out;
}

std::string unescape_field(std::string_view value)
{
    std::string out;
    out.reserve(value.size());
    bool escaped = false;
    for (char const c : value)
    {
        if (!escaped && c == '\\')
        {
            escaped = true;
            continue;
        }

        if (!escaped)
        {
            out += c;
            continue;
        }

        switch (c)
        {
            case 't':
                out += '\t';
                break;
            case 'n':
                out += '\n';
                break;
            case 'r':
                out += '\r';
                break;
            case '\\':
                out += '\\';
                break;
            default:
                out += c;
                break;
        }
        escaped = false;
    }

    if (escaped)
    {
        out += '\\';
    }
    return out;
}

std::vector<std::string> split_tabs(std::string_view line)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (start <= line.size())
    {
        auto const end = line.find('\t', start);
        if (end == std::string_view::npos)
        {
            fields.emplace_back(unescape_field(line.substr(start)));
            break;
        }

        fields.emplace_back(unescape_field(line.substr(start, end - start)));
        start = end + 1;
    }
    return fields;
}

template <typename T>
std::string number(T value)
{
    return std::to_string(value);
}

std::string number(double value)
{
    std::ostringstream out;
    out.precision(std::numeric_limits<double>::max_digits10);
    out << value;
    return out.str();
}

std::string boolean(bool value)
{
    return value ? "1" : "0";
}

void write_row(std::ostream& out, std::initializer_list<std::string> fields)
{
    bool first = true;
    for (auto const& field : fields)
    {
        if (!first)
        {
            out << '\t';
        }
        first = false;
        out << escape_field(field);
    }
    out << '\n';
}

std::string join_lines(std::vector<std::string> const& values)
{
    std::string out;
    for (auto const& value : values)
    {
        if (!out.empty())
        {
            out += '\n';
        }
        out += value;
    }
    return out;
}

std::vector<std::string> split_lines_field(std::string const& value)
{
    std::vector<std::string> out;
    std::istringstream stream(value);
    std::string line;
    while (std::getline(stream, line))
    {
        out.push_back(line);
    }
    return out;
}

template <typename T>
bool parse_integral(std::string const& value, T& out)
{
    T parsed{};
    auto const* first = value.data();
    auto const* last = value.data() + value.size();
    auto const result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last)
    {
        return false;
    }

    out = parsed;
    return true;
}

bool parse_double(std::string const& value, double& out)
{
    char* end = nullptr;
    double const parsed = std::strtod(value.c_str(), &end);
    if (end == value.c_str() || *end != '\0')
    {
        return false;
    }

    out = parsed;
    return true;
}

bool parse_bool(std::string const& value, bool& out)
{
    if (value == "1")
    {
        out = true;
        return true;
    }
    if (value == "0")
    {
        out = false;
        return true;
    }
    return false;
}

bool require_fields(std::vector<std::string> const& fields, std::size_t count, std::string& error)
{
    if (fields.size() == count)
    {
        return true;
    }

    error = "invalid " + fields.front() + " field count: expected " + std::to_string(count) + ", got " +
            std::to_string(fields.size());
    return false;
}

template <typename T>
bool parse_field(std::vector<std::string> const& fields, std::size_t index, T& out, std::string& error)
{
    if (parse_integral(fields[index], out))
    {
        return true;
    }

    error = "invalid numeric field in " + fields.front();
    return false;
}

bool parse_field(std::vector<std::string> const& fields, std::size_t index, double& out, std::string& error)
{
    if (parse_double(fields[index], out))
    {
        return true;
    }

    error = "invalid floating field in " + fields.front();
    return false;
}

bool parse_field(std::vector<std::string> const& fields, std::size_t index, bool& out, std::string& error)
{
    if (parse_bool(fields[index], out))
    {
        return true;
    }

    error = "invalid boolean field in " + fields.front();
    return false;
}

bool parse_perf(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 7, error))
    {
        return false;
    }

    snapshot.performance.distro = fields[1];
    snapshot.performance.kernel_release = fields[2];
    int64_t uptime = 0;
    if (!parse_field(fields, 3, uptime, error) || !parse_field(fields, 4, snapshot.performance.load1, error) ||
        !parse_field(fields, 5, snapshot.performance.load5, error) ||
        !parse_field(fields, 6, snapshot.performance.load15, error))
    {
        return false;
    }

    snapshot.performance.uptime = std::chrono::seconds(uptime);
    return true;
}

bool parse_mem(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 10, error))
    {
        return false;
    }

    auto& memory = snapshot.performance.memory;
    return parse_field(fields, 1, memory.total_bytes, error) &&
           parse_field(fields, 2, memory.available_bytes, error) &&
           parse_field(fields, 3, memory.free_bytes, error) &&
           parse_field(fields, 4, memory.buffers_bytes, error) &&
           parse_field(fields, 5, memory.cached_bytes, error) &&
           parse_field(fields, 6, memory.swap_total_bytes, error) &&
           parse_field(fields, 7, memory.swap_free_bytes, error) &&
           parse_field(fields, 8, memory.pressure_some_avg10, error) &&
           parse_field(fields, 9, memory.pressure_full_avg10, error);
}

bool parse_cpu(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 11, error))
    {
        return false;
    }

    CpuCoreSample cpu;
    cpu.id = fields[1];
    if (!parse_field(fields, 2, cpu.user, error) || !parse_field(fields, 3, cpu.nice, error) ||
        !parse_field(fields, 4, cpu.system, error) || !parse_field(fields, 5, cpu.idle, error) ||
        !parse_field(fields, 6, cpu.iowait, error) || !parse_field(fields, 7, cpu.irq, error) ||
        !parse_field(fields, 8, cpu.softirq, error) || !parse_field(fields, 9, cpu.steal, error) ||
        !parse_field(fields, 10, cpu.usage_percent, error))
    {
        return false;
    }

    snapshot.performance.cpus.push_back(std::move(cpu));
    return true;
}

bool parse_disk(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 32, error))
    {
        return false;
    }

    DiskSample disk;
    disk.name = fields[3];
    disk.model = fields[29];
    disk.vendor = fields[30];
    disk.scheduler = fields[31];
    if (!parse_field(fields, 1, disk.major, error) || !parse_field(fields, 2, disk.minor, error) ||
        !parse_field(fields, 4, disk.reads_completed, error) || !parse_field(fields, 5, disk.reads_merged, error) ||
        !parse_field(fields, 6, disk.writes_completed, error) ||
        !parse_field(fields, 7, disk.writes_merged, error) || !parse_field(fields, 8, disk.sectors_read, error) ||
        !parse_field(fields, 9, disk.sectors_written, error) || !parse_field(fields, 10, disk.read_ms, error) ||
        !parse_field(fields, 11, disk.write_ms, error) || !parse_field(fields, 12, disk.in_flight, error) ||
        !parse_field(fields, 13, disk.io_ms, error) || !parse_field(fields, 14, disk.weighted_io_ms, error) ||
        !parse_field(fields, 15, disk.size_bytes, error) ||
        !parse_field(fields, 16, disk.logical_block_size, error) ||
        !parse_field(fields, 17, disk.physical_block_size, error) ||
        !parse_field(fields, 18, disk.read_bytes_per_sec, error) ||
        !parse_field(fields, 19, disk.write_bytes_per_sec, error) ||
        !parse_field(fields, 20, disk.read_iops, error) || !parse_field(fields, 21, disk.write_iops, error) ||
        !parse_field(fields, 22, disk.utilization_percent, error) ||
        !parse_field(fields, 23, disk.avg_read_latency_ms, error) ||
        !parse_field(fields, 24, disk.avg_write_latency_ms, error) ||
        !parse_field(fields, 25, disk.avg_queue_depth, error) || !parse_field(fields, 26, disk.rotational, error) ||
        !parse_field(fields, 27, disk.removable, error) || !parse_field(fields, 28, disk.partition, error))
    {
        return false;
    }

    snapshot.performance.disks.push_back(std::move(disk));
    return true;
}

bool parse_mount(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 9, error))
    {
        return false;
    }

    MountSample mount;
    mount.source = fields[1];
    mount.mount_point = fields[2];
    mount.filesystem = fields[3];
    mount.options = fields[4];
    if (!parse_field(fields, 5, mount.total_bytes, error) || !parse_field(fields, 6, mount.used_bytes, error) ||
        !parse_field(fields, 7, mount.available_bytes, error) || !parse_field(fields, 8, mount.used_percent, error))
    {
        return false;
    }

    snapshot.performance.mounts.push_back(std::move(mount));
    return true;
}

bool parse_network(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 7, error))
    {
        return false;
    }

    NetworkInterfaceSample network;
    network.name = fields[1];
    if (!parse_field(fields, 2, network.rx_bytes, error) || !parse_field(fields, 3, network.tx_bytes, error) ||
        !parse_field(fields, 4, network.rx_packets, error) || !parse_field(fields, 5, network.tx_packets, error) ||
        !parse_field(fields, 6, network.up, error))
    {
        return false;
    }

    snapshot.performance.networks.push_back(std::move(network));
    return true;
}

bool parse_sensor(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 5, error))
    {
        return false;
    }

    SensorSample sensor;
    sensor.chip = fields[1];
    sensor.label = fields[2];
    sensor.unit = fields[4];
    if (!parse_field(fields, 3, sensor.value, error))
    {
        return false;
    }

    snapshot.performance.sensors.push_back(std::move(sensor));
    return true;
}

bool parse_gpu(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (fields.size() != 8 && fields.size() != 9)
    {
        error = "invalid GPU field count: expected 8 or 9, got " + std::to_string(fields.size());
        return false;
    }

    GpuSample gpu;
    gpu.card = fields[1];
    gpu.vendor = fields[2];
    gpu.device = fields[3];
    gpu.driver = fields[4];
    if (!parse_field(fields, 5, gpu.usage_percent, error) || !parse_field(fields, 6, gpu.vram_used_bytes, error) ||
        !parse_field(fields, 7, gpu.vram_total_bytes, error))
    {
        return false;
    }
    if (fields.size() >= 9 && !parse_field(fields, 8, gpu.usage_available, error))
    {
        return false;
    }

    snapshot.performance.gpus.push_back(std::move(gpu));
    return true;
}

bool parse_bpf(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 5, error))
    {
        return false;
    }

    snapshot.bpf.status = fields[4];
    return parse_field(fields, 1, snapshot.bpf.available, error) &&
           parse_field(fields, 2, snapshot.bpf.loaded, error) &&
           parse_field(fields, 3, snapshot.bpf.privileged, error);
}

bool parse_process(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 34, error))
    {
        return false;
    }

    ProcessRow row;
    row.info.name = fields[3];
    row.info.command = fields[4];
    row.info.user = fields[5];
    row.info.exe_path = fields[6];
    row.info.cwd = fields[7];
    row.info.state = fields[8];
    if (!parse_field(fields, 1, row.info.pid, error) || !parse_field(fields, 2, row.info.ppid, error) ||
        !parse_field(fields, 9, row.info.start_time_ticks, error) ||
        !parse_field(fields, 10, row.info.total_cpu_ticks, error) ||
        !parse_field(fields, 11, row.info.rss_bytes, error) || !parse_field(fields, 12, row.info.vms_bytes, error) ||
        !parse_field(fields, 13, row.info.swap_bytes, error) || !parse_field(fields, 14, row.info.read_bytes, error) ||
        !parse_field(fields, 15, row.info.write_bytes, error) || !parse_field(fields, 16, row.info.fd_count, error) ||
        !parse_field(fields, 17, row.info.uid, error) || !parse_field(fields, 18, row.info.gid, error) ||
        !parse_field(fields, 19, row.info.priority, error) || !parse_field(fields, 20, row.info.nice, error) ||
        !parse_field(fields, 21, row.info.thread_count, error) || !parse_field(fields, 22, row.info.last_cpu, error) ||
        !parse_field(fields, 23, row.info.is_kernel_thread, error) ||
        !parse_field(fields, 24, row.metrics.cpu_percent, error) ||
        !parse_field(fields, 25, row.metrics.rss_bytes, error) ||
        !parse_field(fields, 26, row.metrics.vms_bytes, error) ||
        !parse_field(fields, 27, row.metrics.read_bytes_per_sec, error) ||
        !parse_field(fields, 28, row.metrics.write_bytes_per_sec, error) ||
        !parse_field(fields, 29, row.metrics.rx_bytes_per_sec, error) ||
        !parse_field(fields, 30, row.metrics.tx_bytes_per_sec, error) ||
        !parse_field(fields, 31, row.metrics.gpu_percent, error) ||
        !parse_field(fields, 32, row.metrics.vram_bytes, error) ||
        !parse_field(fields, 33, row.metrics.severity_score, error))
    {
        return false;
    }

    snapshot.processes.push_back(std::move(row));
    return true;
}

bool parse_service(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 8, error))
    {
        return false;
    }

    ServiceUnit service;
    service.name = fields[1];
    service.scope = fields[2];
    service.load_state = fields[3];
    service.active_state = fields[4];
    service.sub_state = fields[5];
    service.description = fields[6];
    service.kind = fields[7];
    snapshot.services.push_back(std::move(service));
    return true;
}

bool parse_startup(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 11, error))
    {
        return false;
    }

    StartupEntry entry;
    entry.name = fields[1];
    entry.source = fields[2];
    entry.kind = fields[3];
    entry.path = fields[4];
    entry.command = fields[5];
    entry.icon = fields[6];
    entry.duplicate_paths = split_lines_field(fields[10]);
    if (!parse_field(fields, 7, entry.enabled, error) || !parse_field(fields, 8, entry.hidden, error) ||
        !parse_field(fields, 9, entry.duplicate, error))
    {
        return false;
    }

    snapshot.startup_entries.push_back(std::move(entry));
    return true;
}

bool parse_socket(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 14, error))
    {
        return false;
    }

    SocketInfo socket;
    socket.protocol = fields[1];
    socket.local_address = fields[2];
    socket.remote_address = fields[4];
    socket.state = fields[6];
    socket.process_name = fields[13];
    bool has_pid = false;
    Pid pid = 0;
    if (!parse_field(fields, 3, socket.local_port, error) || !parse_field(fields, 5, socket.remote_port, error) ||
        !parse_field(fields, 7, socket.inode, error) || !parse_field(fields, 8, socket.rx_bytes_per_sec, error) ||
        !parse_field(fields, 9, socket.tx_bytes_per_sec, error) || !parse_field(fields, 10, socket.uid, error) ||
        !parse_field(fields, 11, has_pid, error))
    {
        return false;
    }

    if (has_pid)
    {
        if (!parse_field(fields, 12, pid, error))
        {
            return false;
        }
        socket.pid = pid;
    }

    snapshot.connections.push_back(std::move(socket));
    return true;
}

bool parse_event(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (!require_fields(fields, 6, error))
    {
        return false;
    }

    ProcessEvent event;
    event.kind = fields[4];
    event.command = fields[5];
    if (!parse_field(fields, 1, event.timestamp_ns, error) || !parse_field(fields, 2, event.pid, error) ||
        !parse_field(fields, 3, event.ppid, error))
    {
        return false;
    }

    snapshot.process_events.push_back(std::move(event));
    return true;
}

bool parse_row(std::vector<std::string> const& fields, SystemSnapshot& snapshot, std::string& error)
{
    if (fields.empty())
    {
        return true;
    }

    if (fields[0] == "PERF")
    {
        return parse_perf(fields, snapshot, error);
    }
    if (fields[0] == "MEM")
    {
        return parse_mem(fields, snapshot, error);
    }
    if (fields[0] == "CPU")
    {
        return parse_cpu(fields, snapshot, error);
    }
    if (fields[0] == "DISK")
    {
        return parse_disk(fields, snapshot, error);
    }
    if (fields[0] == "MOUNT")
    {
        return parse_mount(fields, snapshot, error);
    }
    if (fields[0] == "NET")
    {
        return parse_network(fields, snapshot, error);
    }
    if (fields[0] == "SENSOR")
    {
        return parse_sensor(fields, snapshot, error);
    }
    if (fields[0] == "GPU")
    {
        return parse_gpu(fields, snapshot, error);
    }
    if (fields[0] == "BPF")
    {
        return parse_bpf(fields, snapshot, error);
    }
    if (fields[0] == "BPF_COLLECTOR")
    {
        if (!require_fields(fields, 2, error))
        {
            return false;
        }
        snapshot.bpf.collectors.push_back(fields[1]);
        return true;
    }
    if (fields[0] == "PROC")
    {
        return parse_process(fields, snapshot, error);
    }
    if (fields[0] == "SERVICE")
    {
        return parse_service(fields, snapshot, error);
    }
    if (fields[0] == "STARTUP")
    {
        return parse_startup(fields, snapshot, error);
    }
    if (fields[0] == "SOCKET")
    {
        return parse_socket(fields, snapshot, error);
    }
    if (fields[0] == "EVENT")
    {
        return parse_event(fields, snapshot, error);
    }

    error = "unknown snapshot wire row: " + fields[0];
    return false;
}

} // namespace

void write_snapshot_wire(SystemSnapshot const& snapshot, std::ostream& out)
{
    out << wire_header << '\n';

    auto const& perf = snapshot.performance;
    write_row(out,
              {"PERF",
               perf.distro,
               perf.kernel_release,
               number(perf.uptime.count()),
               number(perf.load1),
               number(perf.load5),
               number(perf.load15)});

    auto const& memory = perf.memory;
    write_row(out,
              {"MEM",
               number(memory.total_bytes),
               number(memory.available_bytes),
               number(memory.free_bytes),
               number(memory.buffers_bytes),
               number(memory.cached_bytes),
               number(memory.swap_total_bytes),
               number(memory.swap_free_bytes),
               number(memory.pressure_some_avg10),
               number(memory.pressure_full_avg10)});

    for (auto const& cpu : perf.cpus)
    {
        write_row(out,
                  {"CPU",
                   cpu.id,
                   number(cpu.user),
                   number(cpu.nice),
                   number(cpu.system),
                   number(cpu.idle),
                   number(cpu.iowait),
                   number(cpu.irq),
                   number(cpu.softirq),
                   number(cpu.steal),
                   number(cpu.usage_percent)});
    }

    for (auto const& disk : perf.disks)
    {
        write_row(out,
                  {"DISK",
                   number(disk.major),
                   number(disk.minor),
                   disk.name,
                   number(disk.reads_completed),
                   number(disk.reads_merged),
                   number(disk.writes_completed),
                   number(disk.writes_merged),
                   number(disk.sectors_read),
                   number(disk.sectors_written),
                   number(disk.read_ms),
                   number(disk.write_ms),
                   number(disk.in_flight),
                   number(disk.io_ms),
                   number(disk.weighted_io_ms),
                   number(disk.size_bytes),
                   number(disk.logical_block_size),
                   number(disk.physical_block_size),
                   number(disk.read_bytes_per_sec),
                   number(disk.write_bytes_per_sec),
                   number(disk.read_iops),
                   number(disk.write_iops),
                   number(disk.utilization_percent),
                   number(disk.avg_read_latency_ms),
                   number(disk.avg_write_latency_ms),
                   number(disk.avg_queue_depth),
                   boolean(disk.rotational),
                   boolean(disk.removable),
                   boolean(disk.partition),
                   disk.model,
                   disk.vendor,
                   disk.scheduler});
    }

    for (auto const& mount : perf.mounts)
    {
        write_row(out,
                  {"MOUNT",
                   mount.source,
                   mount.mount_point,
                   mount.filesystem,
                   mount.options,
                   number(mount.total_bytes),
                   number(mount.used_bytes),
                   number(mount.available_bytes),
                   number(mount.used_percent)});
    }

    for (auto const& network : perf.networks)
    {
        write_row(out,
                  {"NET",
                   network.name,
                   number(network.rx_bytes),
                   number(network.tx_bytes),
                   number(network.rx_packets),
                   number(network.tx_packets),
                   boolean(network.up)});
    }

    for (auto const& sensor : perf.sensors)
    {
        write_row(out, {"SENSOR", sensor.chip, sensor.label, number(sensor.value), sensor.unit});
    }

    for (auto const& gpu : perf.gpus)
    {
        write_row(out,
                  {"GPU",
                   gpu.card,
                   gpu.vendor,
                   gpu.device,
                   gpu.driver,
                   number(gpu.usage_percent),
                   number(gpu.vram_used_bytes),
                   number(gpu.vram_total_bytes),
                   boolean(gpu.usage_available)});
    }

    write_row(out,
              {"BPF",
               boolean(snapshot.bpf.available),
               boolean(snapshot.bpf.loaded),
               boolean(snapshot.bpf.privileged),
               snapshot.bpf.status});
    for (auto const& collector : snapshot.bpf.collectors)
    {
        write_row(out, {"BPF_COLLECTOR", collector});
    }

    for (auto const& row : snapshot.processes)
    {
        auto const& info = row.info;
        auto const& metrics = row.metrics;
        write_row(out,
                  {"PROC",
                   number(info.pid),
                   number(info.ppid),
                   info.name,
                   info.command,
                   info.user,
                   info.exe_path,
                   info.cwd,
                   info.state,
                   number(info.start_time_ticks),
                   number(info.total_cpu_ticks),
                   number(info.rss_bytes),
                   number(info.vms_bytes),
                   number(info.swap_bytes),
                   number(info.read_bytes),
                   number(info.write_bytes),
                   number(info.fd_count),
                   number(info.uid),
                   number(info.gid),
                   number(info.priority),
                   number(info.nice),
                   number(info.thread_count),
                   number(info.last_cpu),
                   boolean(info.is_kernel_thread),
                   number(metrics.cpu_percent),
                   number(metrics.rss_bytes),
                   number(metrics.vms_bytes),
                   number(metrics.read_bytes_per_sec),
                   number(metrics.write_bytes_per_sec),
                   number(metrics.rx_bytes_per_sec),
                   number(metrics.tx_bytes_per_sec),
                   number(metrics.gpu_percent),
                   number(metrics.vram_bytes),
                   number(metrics.severity_score)});
    }

    for (auto const& service : snapshot.services)
    {
        write_row(out,
                  {"SERVICE",
                   service.name,
                   service.scope,
                   service.load_state,
                   service.active_state,
                   service.sub_state,
                   service.description,
                   service.kind});
    }

    for (auto const& entry : snapshot.startup_entries)
    {
        write_row(out,
                  {"STARTUP",
                   entry.name,
                   entry.source,
                   entry.kind,
                   entry.path,
                   entry.command,
                   entry.icon,
                   boolean(entry.enabled),
                   boolean(entry.hidden),
                   boolean(entry.duplicate),
                   join_lines(entry.duplicate_paths)});
    }

    for (auto const& socket : snapshot.connections)
    {
        write_row(out,
                  {"SOCKET",
                   socket.protocol,
                   socket.local_address,
                   number(socket.local_port),
                   socket.remote_address,
                   number(socket.remote_port),
                   socket.state,
                   number(socket.inode),
                   number(socket.rx_bytes_per_sec),
                   number(socket.tx_bytes_per_sec),
                   number(socket.uid),
                   boolean(socket.pid.has_value()),
                   number(socket.pid.value_or(0)),
                   socket.process_name});
    }

    for (auto const& event : snapshot.process_events)
    {
        write_row(out,
                  {"EVENT",
                   number(event.timestamp_ns),
                   number(event.pid),
                   number(event.ppid),
                   event.kind,
                   event.command});
    }
}

std::string snapshot_wire_text(SystemSnapshot const& snapshot)
{
    std::ostringstream out;
    write_snapshot_wire(snapshot, out);
    return out.str();
}

std::optional<SystemSnapshot> parse_snapshot_wire(std::string_view input, std::string& error)
{
    std::istringstream stream{std::string(input)};
    std::string line;
    if (!std::getline(stream, line))
    {
        error = "empty snapshot wire payload";
        return std::nullopt;
    }

    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
    if (line != wire_header)
    {
        error = "invalid snapshot wire header";
        return std::nullopt;
    }

    SystemSnapshot snapshot;
    snapshot.at = std::chrono::steady_clock::now();
    while (std::getline(stream, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty())
        {
            continue;
        }

        auto const fields = split_tabs(line);
        if (!parse_row(fields, snapshot, error))
        {
            return std::nullopt;
        }
    }

    return snapshot;
}

} // namespace lt
