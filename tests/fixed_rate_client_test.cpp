#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <string_view>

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

    const auto close_file = [](std::FILE* file) { std::fclose(file); };
    const std::unique_ptr<std::FILE, decltype(close_file)> output(std::tmpfile(), close_file);
    if (!output) {
        std::perror("tmpfile");
        return 1;
    }

    const auto child = ::fork();
    if (child == -1) {
        std::perror("fork");
        return 1;
    }
    if (child == 0) {
        const auto output_fd = ::fileno(output.get());
        if (::dup2(output_fd, STDOUT_FILENO) != -1) {
            if (output_fd != STDOUT_FILENO) {
                ::close(output_fd);
            }
            ::execl(argv[1], argv[1], "--fixed-rate", "100", "3", static_cast<char*>(nullptr));
        }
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
    std::rewind(output.get());
    bool rested_summary = false;
    bool lateness_summary = false;
    bool send_to_rested_summary = false;
    bool rate_summary = false;
    char line[256];
    while (std::fgets(line, sizeof(line), output.get())) {
        char label[64];
        std::size_t samples = 0;
        double p50 = 0;
        long long p95 = 0;
        if (std::sscanf(line, "%63[^:]: samples=%zu p50=%lf us p95=%lld us",
                        label, &samples, &p50, &p95) == 4 &&
            samples == 3 && p50 >= 0.0 && static_cast<double>(p95) >= p50) {
            const std::string_view name = label;
            rested_summary |= name == "Scheduled-to-RESTED summary";
            lateness_summary |= name == "Send lateness summary";
            send_to_rested_summary |= name == "Send-to-RESTED summary";
        }
        double offered = 0;
        double achieved = 0;
        if (std::sscanf(line, "Fixed-rate rates: offered=%lf buys/s achieved=%lf buys/s", &offered, &achieved) == 2 &&
            offered == 10'000.0 && achieved > 0.0 && std::isfinite(achieved)) {
            rate_summary = true;
        }
    }
    if (!rested_summary || !lateness_summary || !send_to_rested_summary) {
        std::cerr << "Expected all three latency summaries for all three buys.\n";
        return 1;
    }
    if (!rate_summary) {
        std::cerr << "Expected 10,000 offered buys/s and a positive achieved rate.\n";
        return 1;
    }
    return 0;
}
