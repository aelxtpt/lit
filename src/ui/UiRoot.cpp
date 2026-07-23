#include "ui/UiRoot.hpp"

#include "ui/Tables.hpp"

#include <algorithm>
#include <iomanip>
#include <ostream>
#include <sstream>

namespace lt
{

namespace
{

std::string bytes(uint64_t value)
{
    constexpr char const* units[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double scaled = static_cast<double>(value);
    std::size_t unit = 0;
    while (scaled >= 1024.0 && unit + 1 < std::size(units))
    {
        scaled /= 1024.0;
        ++unit;
    }
    std::ostringstream out;
    out << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << scaled << ' ' << units[unit];
    return out.str();
}

std::string pct(double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(1) << value;
    return out.str();
}

std::string endpoint(SocketInfo const& socket, bool local)
{
    std::ostringstream out;
    if (local)
    {
        out << socket.local_address << ':' << socket.local_port;
    }
    else
    {
        out << socket.remote_address << ':' << socket.remote_port;
    }
    return out.str();
}

std::string json_escape(std::string const& value)
{
    std::ostringstream out;
    for (char const c : value)
    {
        switch (c)
        {
            case '\\':
                out << "\\\\";
                break;
            case '"':
                out << "\\\"";
                break;
            case '\n':
                out << "\\n";
                break;
            case '\r':
                out << "\\r";
                break;
            case '\t':
                out << "\\t";
                break;
            default:
                out << c;
                break;
        }
    }
    return out.str();
}

void render_header(SystemSnapshot const& snapshot, std::ostream& out)
{
    auto const& perf = snapshot.performance;
    auto const used = perf.memory.total_bytes > perf.memory.available_bytes
                              ? perf.memory.total_bytes - perf.memory.available_bytes
                              : 0;
    out << "OIT 0.1.0\n";
    out << perf.distro << " | kernel " << perf.kernel_release << " | uptime " << perf.uptime.count() / 3600 << "h "
        << (perf.uptime.count() / 60) % 60 << "m\n";
    out << "Load " << perf.load1 << " " << perf.load5 << " " << perf.load15 << " | CPU ";
    if (!perf.cpus.empty())
    {
        out << pct(perf.cpus.front().usage_percent) << "%";
    }
    else
    {
        out << "n/a";
    }
    out << " | RAM " << bytes(used) << " / " << bytes(perf.memory.total_bytes) << "\n\n";
}

} // namespace

void UiRoot::render(SystemSnapshot const& snapshot, std::ostream& out, CommandLineOptions const& options) const
{
    render_header(snapshot, out);

    out << "Processes (" << snapshot.processes.size() << ")\n";
    ui::write_cell(out, "PID", 8);
    ui::write_cell(out, "CPU%", 8);
    ui::write_cell(out, "MEM", 12);
    ui::write_cell(out, "READ/s", 12);
    ui::write_cell(out, "WRITE/s", 12);
    ui::write_cell(out, "RX/s", 12);
    ui::write_cell(out, "TX/s", 12);
    ui::write_cell(out, "FD", 6);
    ui::write_cell(out, "USER", 12);
    ui::write_cell(out, "STATE", 8);
    out << "NAME\n";

    auto const limit = options.process_limit == 0 ? snapshot.processes.size()
                                                  : std::min(options.process_limit, snapshot.processes.size());
    for (std::size_t i = 0; i < limit; ++i)
    {
        auto const& row = snapshot.processes[i];
        if (!options.show_kernel_processes && row.info.is_kernel_thread)
        {
            continue;
        }
        ui::write_cell(out, std::to_string(row.info.pid), 8);
        ui::write_cell(out, pct(row.metrics.cpu_percent), 8);
        ui::write_cell(out, bytes(row.metrics.rss_bytes), 12);
        ui::write_cell(out, bytes(row.metrics.read_bytes_per_sec), 12);
        ui::write_cell(out, bytes(row.metrics.write_bytes_per_sec), 12);
        ui::write_cell(out, bytes(row.metrics.rx_bytes_per_sec), 12);
        ui::write_cell(out, bytes(row.metrics.tx_bytes_per_sec), 12);
        ui::write_cell(out, std::to_string(row.info.fd_count), 6);
        ui::write_cell(out, row.info.user, 12);
        ui::write_cell(out, row.info.state, 8);
        out << row.info.name << "\n";
    }

    out << "\nPerformance\n";
    out << "  CPUs: " << snapshot.performance.cpus.size() << " | disks: " << snapshot.performance.disks.size()
        << " | network interfaces: " << snapshot.performance.networks.size()
        << " | GPUs: " << snapshot.performance.gpus.size() << " | sensors: " << snapshot.performance.sensors.size()
        << "\n";
    out << "  eBPF: " << snapshot.bpf.status << "\n";
    if (!snapshot.process_events.empty())
    {
        out << "  eBPF process events: " << snapshot.process_events.size() << "\n";
    }

    if (!snapshot.services.empty())
    {
        out << "\nServices (" << snapshot.services.size() << ")\n";
        for (std::size_t i = 0; i < std::min<std::size_t>(snapshot.services.size(), 10); ++i)
        {
            auto const& unit = snapshot.services[i];
            out << "  " << unit.name << " [" << unit.active_state << "/" << unit.sub_state << "] " << unit.description
                << "\n";
        }
    }

    if (!snapshot.startup_entries.empty())
    {
        out << "\nStartup (" << snapshot.startup_entries.size() << ")\n";
        for (std::size_t i = 0; i < std::min<std::size_t>(snapshot.startup_entries.size(), 10); ++i)
        {
            auto const& entry = snapshot.startup_entries[i];
            out << "  " << (entry.enabled ? "on " : "off") << " " << entry.name << " <" << entry.source << ">\n";
        }
    }

    if (!snapshot.connections.empty())
    {
        out << "\nConnections (" << snapshot.connections.size() << ")\n";
        for (std::size_t i = 0; i < std::min<std::size_t>(snapshot.connections.size(), 10); ++i)
        {
            auto const& socket = snapshot.connections[i];
            out << "  " << socket.protocol << " " << endpoint(socket, true) << " -> " << endpoint(socket, false) << " "
                << socket.state;
            if (socket.pid)
            {
                out << " pid=" << *socket.pid << " " << socket.process_name;
            }
            out << "\n";
        }
    }
}

void UiRoot::render_json(SystemSnapshot const& snapshot, std::ostream& out, CommandLineOptions const& options) const
{
    auto const limit = options.process_limit == 0 ? snapshot.processes.size()
                                                  : std::min(options.process_limit, snapshot.processes.size());
    out << "{\n";
    out << "  \"distro\": \"" << json_escape(snapshot.performance.distro) << "\",\n";
    out << "  \"kernel\": \"" << json_escape(snapshot.performance.kernel_release) << "\",\n";
    out << "  \"process_count\": " << snapshot.processes.size() << ",\n";
    out << "  \"service_count\": " << snapshot.services.size() << ",\n";
    out << "  \"startup_count\": " << snapshot.startup_entries.size() << ",\n";
    out << "  \"connection_count\": " << snapshot.connections.size() << ",\n";
    out << "  \"process_event_count\": " << snapshot.process_events.size() << ",\n";
    out << "  \"bpf\": {\"available\": " << (snapshot.bpf.available ? "true" : "false")
        << ", \"loaded\": " << (snapshot.bpf.loaded ? "true" : "false")
        << ", \"privileged\": " << (snapshot.bpf.privileged ? "true" : "false") << ", \"status\": \""
        << json_escape(snapshot.bpf.status) << "\"},\n";
    out << "  \"processes\": [\n";
    for (std::size_t i = 0; i < limit; ++i)
    {
        auto const& row = snapshot.processes[i];
        out << "    {\"pid\": " << row.info.pid << ", \"name\": \"" << json_escape(row.info.name) << "\", \"user\": \""
            << json_escape(row.info.user) << "\", \"state\": \"" << json_escape(row.info.state)
            << "\", \"cpu_percent\": " << row.metrics.cpu_percent << ", \"rss_bytes\": " << row.metrics.rss_bytes
            << ", \"read_bytes_per_sec\": " << row.metrics.read_bytes_per_sec
            << ", \"write_bytes_per_sec\": " << row.metrics.write_bytes_per_sec
            << ", \"rx_bytes_per_sec\": " << row.metrics.rx_bytes_per_sec
            << ", \"tx_bytes_per_sec\": " << row.metrics.tx_bytes_per_sec
            << ", \"severity\": " << row.metrics.severity_score << "}";
        out << (i + 1 == limit ? "\n" : ",\n");
    }
    out << "  ]\n";
    out << "}\n";
}

} // namespace lt
