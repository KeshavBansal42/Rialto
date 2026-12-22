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
    sockaddr_in server_address{};
    server_address.sin_family = AF_INET;
    server_address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    server_address.sin_port = htons(port);

    if (::connect(socket_fd, reinterpret_cast<const sockaddr*>(&server_address), sizeof(server_address)) == -1) {
        std::perror("connect");
        ::close(socket_fd);
        return 1;
    }

    std::cout << "Connected to server\n";

    if (::close(socket_fd) == -1) {
        std::perror("close");
        return 1;
    }

    return 0;
}
