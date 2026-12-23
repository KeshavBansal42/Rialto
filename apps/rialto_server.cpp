#include "socket_fd.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include "rialto/net/codec.hpp"

int main() {
    const rialto::SocketFd listener(::socket(AF_INET, SOCK_STREAM, 0));
    if (listener.get() == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr int reuse_address = 1;
    if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &reuse_address,
                     sizeof(reuse_address)) == -1) {
        std::perror("setsockopt SO_REUSEADDR");
        return 1;
    }

    constexpr std::uint16_t port = 9000;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);

    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
        std::perror("bind");
        return 1;
    }

    constexpr int backlog = 8;
    if (::listen(listener.get(), backlog) == -1) {
        std::perror("listen");
        return 1;
    }

    std::cout << "Listening on 127.0.0.1:" << port << std::endl;

    int accepted_fd;
    do {
        accepted_fd = ::accept(listener.get(), nullptr, nullptr);
    } while (accepted_fd == -1 && errno == EINTR);

    const rialto::SocketFd client(accepted_fd);
    if (client.get() == -1) {
        std::perror("accept");
        return 1;
    }

    constexpr std::uint64_t client_id = 1;
    constexpr auto hello = rialto::net::encodeHello(client_id);
    std::size_t sent_bytes = 0;
    while (sent_bytes < hello.size()) {
        const auto sent = ::send(client.get(), hello.data() + sent_bytes, hello.size() - sent_bytes,
                                 MSG_NOSIGNAL);
        if (sent == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("send");
            return 1;
        }
        if (sent == 0) {
            std::cerr << "send made no progress\n";
            return 1;
        }
        sent_bytes += static_cast<std::size_t>(sent);
    }

    return 0;
}
