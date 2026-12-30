#include "socket_fd.hpp"

#include <array>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <string_view>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

namespace {

bool verifyEcho(int socket_fd) {
    constexpr std::string_view message = "hello";
    std::size_t sent_bytes = 0;
    while (sent_bytes < message.size()) {
        const auto sent = ::send(socket_fd, message.data() + sent_bytes,
                                 message.size() - sent_bytes, MSG_NOSIGNAL);
        if (sent == -1) {
            std::perror("send");
            return false;
        }
        if (sent == 0) {
            std::cerr << "send made no progress\n";
            return false;
        }
        sent_bytes += static_cast<std::size_t>(sent);
    }

    if (::shutdown(socket_fd, SHUT_WR) == -1) {
        std::perror("shutdown");
        return false;
    }

    // Leave one extra byte to detect replies that are longer than the message.
    std::array<char, message.size() + 1> reply;
    std::size_t received_bytes = 0;
    while (received_bytes < reply.size()) {
        const auto received = ::recv(socket_fd, reply.data() + received_bytes,
                                     reply.size() - received_bytes, 0);
        if (received == -1) {
            std::perror("recv");
            return false;
        }
        if (received == 0) {
            break;
        }
        received_bytes += static_cast<std::size_t>(received);
    }

    if (std::string_view(reply.data(), received_bytes) != message) {
        std::cerr << "Echo mismatch\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const rialto::SocketFd client_socket(::socket(AF_INET, SOCK_STREAM, 0));
    if (client_socket.get() == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr int port = 9000;
    sockaddr_in server_address{};
    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    server_address.sin_port = htons(port);

    if (::connect(client_socket.get(), reinterpret_cast<const sockaddr*>(&server_address),
                  sizeof(server_address)) == -1) {
        std::perror("connect");
        return 1;
    }

    std::cout << "Connected to server\n";
    if (!verifyEcho(client_socket.get())) {
        return 1;
    }

    std::cout << "Echo verified\n";
    return 0;
}
