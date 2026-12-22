#include "socket_fd.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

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

    constexpr int port = 9000;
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

    std::cout << "Client connected\n";

    int exit_status = 0;
    char buffer[1024];
    while (exit_status == 0) {
        const auto received_bytes = ::recv(client.get(), buffer, sizeof(buffer), 0);
        if (received_bytes == 0) {
            break;
        }
        if (received_bytes == -1) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("recv");
            exit_status = 1;
            break;
        }

        const auto echo_size = static_cast<std::size_t>(received_bytes);
        std::size_t sent_bytes = 0;
        while (sent_bytes < echo_size) {
            const auto sent = ::send(client.get(), buffer + sent_bytes, echo_size - sent_bytes,
                                     MSG_NOSIGNAL);
            if (sent == -1 && errno == EINTR) {
                continue;
            }
            if (sent <= 0) {
                if (sent == -1) {
                    std::perror("send");
                } else {
                    std::cerr << "send made no progress\n";
                }
                exit_status = 1;
                break;
            }
            sent_bytes += static_cast<std::size_t>(sent);
        }
    }

    return exit_status;
}
