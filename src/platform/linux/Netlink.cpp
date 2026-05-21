#include "platform/linux/Netlink.hpp"

#include "platform/linux/LinuxHelpers.hpp"
#include "platform/linux/Procfs.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace lt
{

namespace
{

std::string tcp_state(uint64_t state)
{
    switch (state)
    {
        case 0x01:
            return "ESTABLISHED";
        case 0x02:
            return "SYN_SENT";
        case 0x03:
            return "SYN_RECV";
        case 0x04:
            return "FIN_WAIT1";
        case 0x05:
            return "FIN_WAIT2";
        case 0x06:
            return "TIME_WAIT";
        case 0x07:
            return "CLOSE";
        case 0x08:
            return "CLOSE_WAIT";
        case 0x09:
            return "LAST_ACK";
        case 0x0A:
            return "LISTEN";
        case 0x0B:
            return "CLOSING";
        default:
            return "UNKNOWN";
    }
}

std::optional<uint64_t> socket_inode_from_link(std::string const& link)
{
    constexpr std::string_view prefix = "socket:[";
    if (!link.starts_with(prefix) || !link.ends_with(']'))
    {
        return std::nullopt;
    }
    auto const number = std::string_view(link).substr(prefix.size(), link.size() - prefix.size() - 1);
    return linux_helpers::parse_u64(number);
}

bool is_pid_dir(std::filesystem::directory_entry const& entry)
{
    if (!entry.is_directory())
    {
        return false;
    }
    auto const name = entry.path().filename().string();
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isdigit(c); });
}

std::string decode_ipv4(std::string_view hex)
{
    if (hex.size() != 8)
    {
        return "0.0.0.0";
    }
    std::array<unsigned, 4> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i)
    {
        bytes[i] = static_cast<unsigned>(linux_helpers::parse_u64(hex.substr(i * 2, 2), 16).value_or(0));
    }
    std::ostringstream out;
    out << bytes[3] << "." << bytes[2] << "." << bytes[1] << "." << bytes[0];
    return out.str();
}

std::string decode_ipv6(std::string_view hex)
{
    if (hex.size() != 32)
    {
        return "::";
    }
    std::array<uint16_t, 8> groups{};
    for (std::size_t i = 0; i < 4; ++i)
    {
        for (std::size_t j = 0; j < 4; ++j)
        {
            auto const src = (i * 8) + ((3 - j) * 2);
            groups[(i * 2) + (j / 2)] = static_cast<uint16_t>(
                    (groups[(i * 2) + (j / 2)] << 8U) | linux_helpers::parse_u64(hex.substr(src, 2), 16).value_or(0));
        }
    }
    std::ostringstream out;
    out << std::hex;
    for (std::size_t i = 0; i < groups.size(); ++i)
    {
        if (i != 0)
        {
            out << ":";
        }
        out << groups[i];
    }
    return out.str();
}

std::pair<std::string, uint16_t> decode_endpoint(std::string_view value, bool ipv6)
{
    auto const colon = value.find(':');
    if (colon == std::string_view::npos)
    {
        return {"", 0};
    }
    auto const address = value.substr(0, colon);
    auto const port = value.substr(colon + 1);
    return {ipv6 ? decode_ipv6(address) : decode_ipv4(address),
            static_cast<uint16_t>(linux_helpers::parse_u64(port, 16).value_or(0))};
}

} // namespace

std::optional<SocketInfo> parse_proc_net_socket_line(std::string_view line, std::string protocol, bool ipv6)
{
    auto const fields = linux_helpers::split_ws(line);
    if (fields.size() < 10 || fields[0] == "sl")
    {
        return std::nullopt;
    }

    SocketInfo socket;
    socket.protocol = std::move(protocol);
    auto const local = decode_endpoint(fields[1], ipv6);
    auto const remote = decode_endpoint(fields[2], ipv6);
    socket.local_address = local.first;
    socket.local_port = local.second;
    socket.remote_address = remote.first;
    socket.remote_port = remote.second;
    auto const state = linux_helpers::parse_u64(fields[3], 16).value_or(0);
    socket.state = socket.protocol.starts_with("tcp") ? tcp_state(state) : "OPEN";
    socket.uid = static_cast<uint32_t>(linux_helpers::parse_u64(fields[7]).value_or(0));
    socket.inode = linux_helpers::parse_u64(fields[9]).value_or(0);
    return socket;
}

NetworkProvider::NetworkProvider(std::filesystem::path proc_root) : proc_root_(std::move(proc_root)) {}

std::vector<SocketInfo> NetworkProvider::list_connections() const
{
    std::vector<SocketInfo> sockets;
    for (auto table : {read_table(proc_root_ / "net" / "tcp", "tcp4", false),
                       read_table(proc_root_ / "net" / "tcp6", "tcp6", true),
                       read_table(proc_root_ / "net" / "udp", "udp4", false),
                       read_table(proc_root_ / "net" / "udp6", "udp6", true)})
    {
        sockets.insert(sockets.end(), table.begin(), table.end());
    }

    auto const owners = inode_process_map();
    for (auto& socket : sockets)
    {
        if (auto const owner = owners.find(socket.inode); owner != owners.end())
        {
            socket.pid = owner->second.first;
            socket.process_name = owner->second.second;
        }
    }

    std::sort(sockets.begin(), sockets.end(), [](auto const& lhs, auto const& rhs) {
        if (lhs.protocol != rhs.protocol)
        {
            return lhs.protocol < rhs.protocol;
        }
        if (lhs.local_port != rhs.local_port)
        {
            return lhs.local_port < rhs.local_port;
        }
        return lhs.local_address < rhs.local_address;
    });
    return sockets;
}

std::vector<SocketInfo> NetworkProvider::list_process_sockets(Pid pid) const
{
    auto const all = list_connections();
    std::vector<SocketInfo> out;
    for (auto const& socket : all)
    {
        if (socket.pid == pid)
        {
            out.push_back(socket);
        }
    }
    return out;
}

std::unordered_map<uint64_t, std::pair<Pid, std::string>> NetworkProvider::inode_process_map() const
{
    std::unordered_map<uint64_t, std::pair<Pid, std::string>> owners;
    std::error_code ec;
    for (auto const& proc : std::filesystem::directory_iterator(proc_root_, ec))
    {
        if (!is_pid_dir(proc))
        {
            continue;
        }
        auto const pid = static_cast<Pid>(std::stoi(proc.path().filename().string()));
        auto const comm =
                linux_helpers::trim(linux_helpers::read_text_file(proc.path() / "comm").value_or(std::to_string(pid)));
        for (auto const& fd : std::filesystem::directory_iterator(proc.path() / "fd", ec))
        {
            auto const link = linux_helpers::read_symlink_string(fd.path());
            if (auto const inode = socket_inode_from_link(link))
            {
                owners.try_emplace(*inode, pid, comm);
            }
        }
    }
    return owners;
}

std::vector<SocketInfo>
NetworkProvider::read_table(std::filesystem::path const& path, std::string const& protocol, bool ipv6) const
{
    std::vector<SocketInfo> sockets;
    bool first = true;
    for (auto const& line : linux_helpers::read_lines(path))
    {
        if (first)
        {
            first = false;
            continue;
        }
        if (auto socket = parse_proc_net_socket_line(line, protocol, ipv6))
        {
            sockets.push_back(std::move(*socket));
        }
    }
    return sockets;
}

} // namespace lt
