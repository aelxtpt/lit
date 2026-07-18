#include "Test.hpp"
#include "gui/GuiConnectionSelection.hpp"

namespace lt::test
{
namespace
{

SocketInfo macos_socket(uint16_t local_port)
{
    return SocketInfo{.protocol = "tcp4",
                      .local_address = "127.0.0.1",
                      .local_port = local_port,
                      .remote_address = "0.0.0.0",
                      .remote_port = 0,
                      .state = "LISTEN",
                      .inode = 0,
                      .uid = 501,
                      .pid = 42,
                      .process_name = "server"};
}

void zero_inode_socket_keeps_a_stable_selection_key()
{
    auto socket = macos_socket(8080);
    auto const key = connection_selection_key(socket);

    socket.rx_bytes_per_sec = 4096;
    socket.tx_bytes_per_sec = 2048;

    require(key == connection_selection_key(socket), "socket rates should not invalidate the selection key");
}

void zero_inode_socket_endpoints_remain_distinct()
{
    auto const first = connection_selection_key(macos_socket(8080));
    auto const second = connection_selection_key(macos_socket(9090));

    require(first != second, "zero-inode sockets with different endpoints should not share a selection key");
}

} // namespace

void gui_connection_selection_tests(std::vector<Case>& cases)
{
    cases.push_back({"gui connection selection survives zero socket inodes",
                     zero_inode_socket_keeps_a_stable_selection_key});
    cases.push_back({"gui connection selection distinguishes zero-inode endpoints",
                     zero_inode_socket_endpoints_remain_distinct});
}

} // namespace lt::test
