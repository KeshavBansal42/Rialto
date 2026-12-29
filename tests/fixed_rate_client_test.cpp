#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <iostream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "server_test_support.hpp"
#include "socket_fd.hpp"

namespace {

bool serveThreeBuys(int listener) {
    using namespace rialto::net;
    using rialto::test::expectBytes;
    if (!rialto::test::waitForInput(listener)) {
        std::cerr << "Expected the fixed-rate client to connect.\n";
        return false;
    }
    const rialto::SocketFd client(::accept(listener, nullptr, nullptr));
    const auto fd = client.get();
    if (fd == -1 || !sendAll(fd, encodeHello(1))) {
        std::cerr << "Could not send HELLO to the fixed-rate client.\n";
        return false;
    }

    for (std::uint64_t id = 1; id <= 3; ++id) {
        if (!expectBytes(fd, encodeNewLimit(id, 0, 100, 10))) {
            std::cerr << "Expected buy " << id << " before sending any order replies.\n";
            return false;
        }
    }
    for (std::uint64_t id = 1; id <= 3; ++id) {
        const auto event_sequence = 3 * (id - 1) + 1;
        if (!sendAll(fd, encodeAccepted(id, event_sequence, id)) ||
            !sendAll(fd, encodeRested(id, event_sequence + 1, id, 10))) {
            std::cerr << "Could not send both replies for buy " << id << ".\n";
            return false;
        }
    }
    if (!rialto::test::expectEof(fd)) {
        std::cerr << "Expected the client to close the connection after reading all replies.\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_client.\n";
        return 1;
    }
    const rialto::SocketFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (listener.get() == -1) {
        std::perror("socket");
        return 1;
    }
    constexpr int reuse_address = 1;
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(9000);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address)) == -1 ||
        ::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1 ||
        ::listen(listener.get(), 1) == -1) {
        std::perror("fixed-rate test listener");
        return 1;
    }

    const auto child = ::fork();
    if (child == -1) {
        std::perror("fork");
        return 1;
    }
    if (child == 0) {
        ::execl(argv[1], argv[1], "--fixed-rate", "100", "3", static_cast<char*>(nullptr));
        ::_exit(1);
    }

    const bool served = serveThreeBuys(listener.get());
    if (!served) {
        ::kill(child, SIGTERM);
    }
    int status = 0;
    pid_t waited;
    do {
        waited = ::waitpid(child, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (!served || waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::cerr << "Expected the fixed-rate client to complete all three buys successfully.\n";
        return 1;
    }
    return 0;
}
