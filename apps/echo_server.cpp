#include <cstddef>
#include <cstdio>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

int main() {
    const int socket_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd == -1) {
        std::perror("socket");
        return 1;
    }

    constexpr int reuse_address = 1;
    if (::setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address)) == -1) {
        std::perror("setsockopt SO_REUSEADDR");
        ::close(socket_fd);
        return 1;
    }

    constexpr int port = 9000;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);

    if (::bind(socket_fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
        std::perror("bind");
        ::close(socket_fd);
        return 1;
    }

    constexpr int backlog = 8;
    if (::listen(socket_fd, backlog) == -1) {
        std::perror("listen");
        ::close(socket_fd);
        return 1;
    }

    std::cout << "Listening on 127.0.0.1:" << port << std::endl;

    const int client_fd = ::accept(socket_fd, nullptr, nullptr);
    if (client_fd == -1) {
        std::perror("accept");
        ::close(socket_fd);
        return 1;
    }

    std::cout << "Client connected\n";

    int exit_status = 0;
    char buffer[1024];
    while (exit_status == 0) {
        const auto received_bytes = ::recv(client_fd, buffer, sizeof(buffer), 0);
        if (received_bytes == 0) {
            break;
        }
        if (received_bytes == -1) {
            std::perror("recv");
            exit_status = 1;
            break;
        }

        const auto echo_size = static_cast<std::size_t>(received_bytes);
        std::size_t sent_bytes = 0;
        while (sent_bytes < echo_size) {
            const auto sent = ::send(client_fd, buffer + sent_bytes, echo_size - sent_bytes, MSG_NOSIGNAL);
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

    if (::close(client_fd) == -1) {
        std::perror("close client");
        exit_status = 1;
    }
    if (::close(socket_fd) == -1) {
        std::perror("close listener");
        exit_status = 1;
    }

    return exit_status;
}
