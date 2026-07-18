#include "model/ProcessDetailsWire.hpp"

#include <charconv>
#include <cstdlib>
#include <initializer_list>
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

constexpr std::string_view wire_header = "OIT-PROCESS-DETAILS-V1";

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

    error = "expected " + std::to_string(count) + " fields, got " + std::to_string(fields.size());
    return false;
}

template <typename T>
bool parse_field(std::vector<std::string> const& fields, std::size_t index, T& out, std::string& error)
{
    if (parse_integral(fields[index], out))
    {
        return true;
    }

    error = "invalid numeric field " + std::to_string(index) + ": " + fields[index];
    return false;
}

bool parse_field(std::vector<std::string> const& fields, std::size_t index, double& out, std::string& error)
{
    if (parse_double(fields[index], out))
    {
        return true;
    }

    error = "invalid numeric field " + std::to_string(index) + ": " + fields[index];
    return false;
}

bool parse_field(std::vector<std::string> const& fields, std::size_t index, bool& out, std::string& error)
{
    if (parse_bool(fields[index], out))
    {
        return true;
    }

    error = "invalid boolean field " + std::to_string(index) + ": " + fields[index];
    return false;
}

void write_process_info_row(std::ostream& out, std::string const& tag, ProcessInfo const& info)
{
    write_row(out,
              {tag,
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
               boolean(info.is_kernel_thread)});
}

bool parse_process_info(std::vector<std::string> const& fields, ProcessInfo& info, std::string& error)
{
    if (!require_fields(fields, 24, error))
    {
        return false;
    }

    info.name = fields[3];
    info.command = fields[4];
    info.user = fields[5];
    info.exe_path = fields[6];
    info.cwd = fields[7];
    info.state = fields[8];
    return parse_field(fields, 1, info.pid, error) && parse_field(fields, 2, info.ppid, error) &&
           parse_field(fields, 9, info.start_time_ticks, error) &&
           parse_field(fields, 10, info.total_cpu_ticks, error) &&
           parse_field(fields, 11, info.rss_bytes, error) && parse_field(fields, 12, info.vms_bytes, error) &&
           parse_field(fields, 13, info.swap_bytes, error) && parse_field(fields, 14, info.read_bytes, error) &&
           parse_field(fields, 15, info.write_bytes, error) && parse_field(fields, 16, info.fd_count, error) &&
           parse_field(fields, 17, info.uid, error) && parse_field(fields, 18, info.gid, error) &&
           parse_field(fields, 19, info.priority, error) && parse_field(fields, 20, info.nice, error) &&
           parse_field(fields, 21, info.thread_count, error) && parse_field(fields, 22, info.last_cpu, error) &&
           parse_field(fields, 23, info.is_kernel_thread, error);
}

bool parse_thread(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
{
    if (!require_fields(fields, 7, error))
    {
        return false;
    }

    ThreadInfo thread;
    thread.name = fields[2];
    thread.state = fields[3];
    if (!parse_field(fields, 1, thread.tid, error) || !parse_field(fields, 4, thread.cpu_percent, error) ||
        !parse_field(fields, 5, thread.priority, error) || !parse_field(fields, 6, thread.nice, error))
    {
        return false;
    }

    details.threads.push_back(std::move(thread));
    return true;
}

bool parse_fd(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
{
    if (!require_fields(fields, 4, error))
    {
        return false;
    }

    FileDescriptorInfo fd;
    fd.target = fields[2];
    fd.kind = fields[3];
    if (!parse_field(fields, 1, fd.fd, error))
    {
        return false;
    }

    details.fds.push_back(std::move(fd));
    return true;
}

bool parse_map(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
{
    if (!require_fields(fields, 8, error))
    {
        return false;
    }

    MemoryMapInfo map;
    map.permissions = fields[3];
    map.device = fields[5];
    map.path = fields[7];
    if (!parse_field(fields, 1, map.start, error) || !parse_field(fields, 2, map.end, error) ||
        !parse_field(fields, 4, map.offset, error) || !parse_field(fields, 6, map.inode, error))
    {
        return false;
    }

    details.maps.push_back(std::move(map));
    return true;
}

bool parse_socket(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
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

    details.sockets.push_back(std::move(socket));
    return true;
}

bool parse_credentials(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
{
    if (!require_fields(fields, 13, error))
    {
        return false;
    }

    details.credentials.capabilities_effective = fields[9];
    details.credentials.capabilities_permitted = fields[10];
    details.credentials.seccomp = fields[11];
    details.credentials.no_new_privs = fields[12];
    return parse_field(fields, 1, details.credentials.real_uid, error) &&
           parse_field(fields, 2, details.credentials.effective_uid, error) &&
           parse_field(fields, 3, details.credentials.saved_uid, error) &&
           parse_field(fields, 4, details.credentials.fs_uid, error) &&
           parse_field(fields, 5, details.credentials.real_gid, error) &&
           parse_field(fields, 6, details.credentials.effective_gid, error) &&
           parse_field(fields, 7, details.credentials.saved_gid, error) &&
           parse_field(fields, 8, details.credentials.fs_gid, error);
}

bool parse_row(std::vector<std::string> const& fields, ProcessDetails& details, std::string& error)
{
    if (fields.empty())
    {
        return true;
    }

    if (fields[0] == "INFO")
    {
        return parse_process_info(fields, details.info, error);
    }
    if (fields[0] == "PARENT")
    {
        ProcessInfo parent;
        if (!parse_process_info(fields, parent, error))
        {
            return false;
        }
        details.parent = std::move(parent);
        return true;
    }
    if (fields[0] == "CHILD")
    {
        ProcessInfo child;
        if (!parse_process_info(fields, child, error))
        {
            return false;
        }
        details.children.push_back(std::move(child));
        return true;
    }
    if (fields[0] == "THREAD")
    {
        return parse_thread(fields, details, error);
    }
    if (fields[0] == "FD")
    {
        return parse_fd(fields, details, error);
    }
    if (fields[0] == "MAP")
    {
        return parse_map(fields, details, error);
    }
    if (fields[0] == "SOCKET")
    {
        return parse_socket(fields, details, error);
    }
    if (fields[0] == "ENV")
    {
        if (!require_fields(fields, 3, error))
        {
            return false;
        }
        details.environment[fields[1]] = fields[2];
        return true;
    }
    if (fields[0] == "CRED")
    {
        return parse_credentials(fields, details, error);
    }
    if (fields[0] == "NS")
    {
        if (!require_fields(fields, 3, error))
        {
            return false;
        }
        details.namespaces.links[fields[1]] = fields[2];
        return true;
    }
    if (fields[0] == "CGROUP")
    {
        if (!require_fields(fields, 2, error))
        {
            return false;
        }
        details.cgroup.entries.push_back(fields[1]);
        return true;
    }

    error = "unknown process details wire row: " + fields[0];
    return false;
}

} // namespace

void write_process_details_wire(ProcessDetails const& details, std::ostream& out)
{
    out << wire_header << '\n';

    write_process_info_row(out, "INFO", details.info);
    if (details.parent)
    {
        write_process_info_row(out, "PARENT", *details.parent);
    }
    for (auto const& child : details.children)
    {
        write_process_info_row(out, "CHILD", child);
    }
    for (auto const& thread : details.threads)
    {
        write_row(out,
                  {"THREAD",
                   number(thread.tid),
                   thread.name,
                   thread.state,
                   number(thread.cpu_percent),
                   number(thread.priority),
                   number(thread.nice)});
    }
    for (auto const& fd : details.fds)
    {
        write_row(out, {"FD", number(fd.fd), fd.target, fd.kind});
    }
    for (auto const& map : details.maps)
    {
        write_row(out,
                  {"MAP",
                   number(map.start),
                   number(map.end),
                   map.permissions,
                   number(map.offset),
                   map.device,
                   number(map.inode),
                   map.path});
    }
    for (auto const& socket : details.sockets)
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
    for (auto const& [key, value] : details.environment)
    {
        write_row(out, {"ENV", key, value});
    }

    auto const& credentials = details.credentials;
    write_row(out,
              {"CRED",
               number(credentials.real_uid),
               number(credentials.effective_uid),
               number(credentials.saved_uid),
               number(credentials.fs_uid),
               number(credentials.real_gid),
               number(credentials.effective_gid),
               number(credentials.saved_gid),
               number(credentials.fs_gid),
               credentials.capabilities_effective,
               credentials.capabilities_permitted,
               credentials.seccomp,
               credentials.no_new_privs});

    for (auto const& [name, link] : details.namespaces.links)
    {
        write_row(out, {"NS", name, link});
    }
    for (auto const& entry : details.cgroup.entries)
    {
        write_row(out, {"CGROUP", entry});
    }
}

std::string process_details_wire_text(ProcessDetails const& details)
{
    std::ostringstream out;
    write_process_details_wire(details, out);
    return out.str();
}

std::optional<ProcessDetails> parse_process_details_wire(std::string_view input, std::string& error)
{
    std::istringstream stream{std::string(input)};
    std::string line;
    if (!std::getline(stream, line))
    {
        error = "empty process details wire payload";
        return std::nullopt;
    }

    if (!line.empty() && line.back() == '\r')
    {
        line.pop_back();
    }
    if (line != wire_header)
    {
        error = "invalid process details wire header";
        return std::nullopt;
    }

    ProcessDetails details;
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

        auto fields = split_tabs(line);
        if (!parse_row(fields, details, error))
        {
            return std::nullopt;
        }
    }

    return details;
}

} // namespace lt
