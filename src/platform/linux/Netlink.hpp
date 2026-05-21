#pragma once

#include "model/Types.hpp"

#include <filesystem>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace lt
{

std::optional<SocketInfo> parse_proc_net_socket_line(std::string_view line, std::string protocol, bool ipv6);

class NetworkProvider
{
public:
    explicit NetworkProvider(std::filesystem::path proc_root = "/proc");
    [[nodiscard]] std::vector<SocketInfo> list_connections() const;
    [[nodiscard]] std::vector<SocketInfo> list_process_sockets(Pid pid) const;

private:
    [[nodiscard]] std::unordered_map<uint64_t, std::pair<Pid, std::string>> inode_process_map() const;
    [[nodiscard]] std::vector<SocketInfo>
    read_table(std::filesystem::path const& path, std::string const& protocol, bool ipv6) const;

    std::filesystem::path proc_root_;
};

} // namespace lt
