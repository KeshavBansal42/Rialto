#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <span>
#include <string_view>
#include <thread>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "socket_fd.hpp"

namespace {

using namespace std::chrono_literals;

class ChildProcess {
public:
    explicit ChildProcess(pid_t pid) : pid_(pid) {}
    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;

    ~ChildProcess() {
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            while (::waitpid(pid_, nullptr, 0) == -1 && errno == EINTR) {
            }
        }
    }

    bool interrupt() const {
        return ::kill(pid_, SIGINT) == 0;
    }

    std::optional<int> waitForExit() {
        const auto deadline = std::chrono::steady_clock::now() + 2s;
        while (std::chrono::steady_clock::now() < deadline) {
            int status = 0;
            const auto exited = ::waitpid(pid_, &status, WNOHANG);
            if (exited == pid_) {
                pid_ = -1;
                return status;
            }
            if (exited == -1 && errno != EINTR) {
                return std::nullopt;
            }
            std::this_thread::sleep_for(10ms);
        }
        return std::nullopt;
    }

private:
    pid_t pid_;
};

bool waitForInput(int fd) {
    pollfd watched{fd, POLLIN, 0};
    int ready;
    do {
        ready = ::poll(&watched, 1, 2000);
    } while (ready == -1 && errno == EINTR);
    return ready == 1;
}

template <typename Buffer>
bool expectBytes(int fd, const Buffer& expected) {
    const auto bytes = std::as_bytes(std::span(expected));
    std::array<std::byte, 256> actual{};
    if (bytes.size() > actual.size()) {
        return false;
    }
    std::size_t received = 0;
    while (received < bytes.size()) {
        if (!waitForInput(fd)) {
            return false;
        }
        const auto count = ::read(fd, actual.data() + received, bytes.size() - received);
        if (count == -1 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            return false;
        }
        received += static_cast<std::size_t>(count);
    }
    return std::ranges::equal(std::span(actual).first(received), bytes);
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    int pipe_fds[2];
    if (::pipe2(pipe_fds, O_CLOEXEC) == -1) {
        std::perror("pipe2");
        return 1;
    }
    const rialto::SocketFd server_output(pipe_fds[0]);
    rialto::SocketFd output_writer(pipe_fds[1]);
    const auto pid = ::fork();
    if (pid == -1) {
        std::perror("fork");
        return 1;
    }
    if (pid == 0) {
        if (::dup2(output_writer.get(), STDOUT_FILENO) != -1) {
            ::execl(argv[1], argv[1], static_cast<char*>(nullptr));
            std::perror("execl rialto_server");
        } else {
            std::perror("dup2");
        }
        ::_exit(1);
    }
    ChildProcess server(pid);
    output_writer = rialto::SocketFd(-1);

    constexpr std::uint16_t port = 9000;
    constexpr std::string_view startup = "Listening on 127.0.0.1:9000\n";
    if (!expectBytes(server_output.get(), startup)) {
        std::cerr << "The test server did not announce that it was listening.\n";
        return 1;
    }

    const rialto::SocketFd client(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (client.get() == -1) {
        std::perror("socket");
        return 1;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    if (::connect(client.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
        std::perror("connect");
        return 1;
    }

    using namespace rialto::net;
    constexpr std::uint64_t order_id = 42;
    if (!expectBytes(client.get(), encodeHello(1)) ||
        !sendAll(client.get(), encodeNewLimit(order_id, 0, 100, 10)) ||
        !expectBytes(client.get(), encodeAccepted(1, 1, order_id)) ||
        !expectBytes(client.get(), encodeRested(1, 2, order_id, 10))) {
        std::cerr << "Expected HELLO, then ACCEPTED and RESTED for the buy of 10 at 100.\n";
        return 1;
    }

    char extra;
    if (!server.interrupt() || !waitForInput(client.get()) || ::read(client.get(), &extra, 1) != 0) {
        std::cerr << "Expected EOF on the connected client after sending SIGINT.\n";
        return 1;
    }
    const auto status = server.waitForExit();
    if (!status || !WIFEXITED(*status) || WEXITSTATUS(*status) != 0) {
        std::cerr << "Expected rialto_server to exit with status 0 after SIGINT.\n";
        return 1;
    }
    return 0;
}
