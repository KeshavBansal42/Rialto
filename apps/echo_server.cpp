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

    std::cout << "Listening on 127.0.0.1:" << port << '\n';

    if (::close(socket_fd) == -1) {
        std::perror("close");
        return 1;
    }

    return 0;
}
