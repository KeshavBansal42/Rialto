#include "socket_fd.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <span>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"
#include "rialto/net/socket_io.hpp"

namespace {

std::optional<std::uint64_t> receiveClientId(int socket_fd) {
    rialto::net::ReceiveBuffer buffer;
    std::array<std::uint8_t, 256> incoming;
    while (true) {
        const auto received = ::recv(socket_fd, incoming.data(), incoming.size(), 0);
        if (received == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("recv");
            return std::nullopt;
        }
        if (received == 0) {
            std::cerr << "Server closed before sending a complete HELLO frame.\n";
            return std::nullopt;
        }

        const std::span<const std::uint8_t> received_bytes{
            incoming.data(), static_cast<std::size_t>(received)};
        if (!buffer.append(received_bytes)) {
            std::cerr << "Receive buffer is full.\n";
            return std::nullopt;
        }

        const auto frame = rialto::net::peekFrame(buffer.bytes());
        if (frame.status == rialto::net::FrameStatus::NeedMore) {
            continue;
        }
        if (frame.status == rialto::net::FrameStatus::InvalidHeader) {
            std::cerr << "Invalid HELLO header.\n";
            return std::nullopt;
        }

        const auto client_id = rialto::net::decodeHello(buffer.bytes().first(frame.frame_size));
        if (!client_id) {
            std::cerr << "Expected a HELLO frame from the server.\n";
        }
        return client_id;
    }
}

} // namespace

int main() {
    const rialto::SocketFd client_socket(::socket(AF_INET, SOCK_STREAM, 0));
    if (client_socket.get() == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr std::uint16_t port = 9000;
    sockaddr_in server_address{};
    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    server_address.sin_port = htons(port);

    if (::connect(client_socket.get(), reinterpret_cast<const sockaddr*>(&server_address),
                  sizeof(server_address)) == -1) {
        std::perror("connect");
        return 1;
    }

    const auto client_id = receiveClientId(client_socket.get());
    if (!client_id) {
        return 1;
    }

    std::cout << "Client ID: " << *client_id << '\n';
    constexpr auto order = rialto::net::encodeNewLimit(1, 0, 100, 10);
    if (!rialto::net::sendAll(client_socket.get(), order)) {
        return 1;
    }
    return 0;
}
