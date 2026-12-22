#include <cstdio>
#include <iostream>

#include <sys/socket.h>
#include <unistd.h>

int main() {
    const int socket_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (socket_fd == -1) {
        std::perror("socket");
        return 1;
    }

    std::cout << "Socket created\n";

    if (::close(socket_fd) == -1) {
        std::perror("close");
        return 1;
    }

    return 0;
}
