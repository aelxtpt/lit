#pragma once

#include "model/Types.hpp"

#include <optional>
#include <string>

namespace lt
{

struct ConnectionSelectionKey
{
    std::string protocol;
    std::string local_address;
    uint16_t local_port = 0;
    std::string remote_address;
    uint16_t remote_port = 0;
    std::string state;
    uint64_t inode = 0;
    uint32_t uid = 0;
    std::optional<Pid> pid;
    std::string process_name;

    bool operator==(ConnectionSelectionKey const&) const = default;
};

[[nodiscard]] inline ConnectionSelectionKey connection_selection_key(SocketInfo const& socket)
{
    // macOS does not expose Linux socket inodes, so endpoints and ownership form the fallback identity.
    return ConnectionSelectionKey{.protocol = socket.protocol,
                                  .local_address = socket.local_address,
                                  .local_port = socket.local_port,
                                  .remote_address = socket.remote_address,
                                  .remote_port = socket.remote_port,
                                  .state = socket.state,
                                  .inode = socket.inode,
                                  .uid = socket.uid,
                                  .pid = socket.pid,
                                  .process_name = socket.process_name};
}

} // namespace lt
