#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "journal_test_support.hpp"
#include "server_test_support.hpp"

namespace {

bool expectReplay(const char* executable, const std::filesystem::path& journal_path,
                  int expected_exit, std::string_view expected_output) {
    int descriptors[2];
    if (::pipe2(descriptors, O_CLOEXEC) == -1) {
        std::perror("pipe2");
        return false;
    }
    const rialto::SocketFd read_end(descriptors[0]);
    rialto::SocketFd write_end(descriptors[1]);
    const auto pid = ::fork();
    if (pid == -1) {
        std::perror("fork");
        return false;
    }
    if (pid == 0) {
        if (::dup2(write_end.get(), STDOUT_FILENO) != -1 && ::dup2(write_end.get(), STDERR_FILENO) != -1) {
            ::execl(executable, executable, journal_path.c_str(), static_cast<char*>(nullptr));
        }
        ::_exit(127);
    }
    write_end = rialto::SocketFd(-1);

    std::string output;
    std::array<char, 256> buffer;
    ssize_t received;
    do {
        received = ::read(read_end.get(), buffer.data(), buffer.size());
        if (received > 0) {
            output.append(buffer.data(), static_cast<std::size_t>(received));
        }
    } while (received > 0 || (received == -1 && errno == EINTR));

    int status = 0;
    pid_t waited;
    do {
        waited = ::waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (received != 0 || waited != pid || !WIFEXITED(status) || WEXITSTATUS(status) != expected_exit ||
        output != expected_output) {
        std::cerr << "Expected rialto_replay to exit with status " << expected_exit
                  << " and print\n" << expected_output << "Actual output\n" << output;
        return false;
    }
    return true;
}

bool recordLiveSession(const char* server_path, const std::filesystem::path& journal_path) {
    using namespace rialto::net;
    using rialto::test::expectBytes;
    constexpr std::uint64_t buy_id = 7;
    constexpr std::uint64_t sell_id = 8;

    rialto::test::ServerProcess server(server_path, /*capture_stderr=*/true, {"--journal", journal_path.c_str()});
    if (!server.waitForStartup()) {
        std::cerr << "Expected the journal-enabled server to start.\n" << server.readErrors();
        return false;
    }

    const auto buyer = rialto::test::connectClient();
    if (buyer.get() == -1 || !expectBytes(buyer.get(), encodeHello(1)) ||
        !sendAll(buyer.get(), encodeNewLimit(buy_id, 0, 100, 10)) ||
        !expectBytes(buyer.get(), encodeAccepted(1, 1, buy_id)) ||
        !expectBytes(buyer.get(), encodeRested(1, 2, buy_id, 10))) {
        std::cerr << "Expected the live server to rest a buy of 10 at 100.\n";
        return false;
    }

    const auto seller = rialto::test::connectClient();
    if (seller.get() == -1 || !expectBytes(seller.get(), encodeHello(2)) ||
        !sendAll(seller.get(), encodeNewMarket(sell_id, 1, 4)) ||
        !expectBytes(seller.get(), encodeAccepted(2, 4, sell_id)) ||
        !expectBytes(buyer.get(), encodeFill(2, 5, buy_id, 5, 100, 4, 6)) ||
        !expectBytes(seller.get(), encodeFill(2, 6, sell_id, 5, 100, 4, 0))) {
        std::cerr << "Expected the market sell to trade 4 at 100 and leave 6 on the bid.\n";
        return false;
    }
    if (!server.interrupt() || !rialto::test::expectEof(buyer.get()) || !rialto::test::expectEof(seller.get()) ||
        !server.waitForSuccessfulExit()) {
        std::cerr << "Expected SIGINT to stop the server and flush its journal.\n" << server.readErrors();
        return false;
    }
    return true;
}

bool testReplayCli(const char* server_path, const char* replay_path, const std::filesystem::path& journal_path) {
    if (!recordLiveSession(server_path, journal_path) ||
        !expectReplay(replay_path, journal_path, 0, "Last command replayed: 2\nBids (1)\n  6 at 100\nAsks (0)\n")) {
        return false;
    }

    std::error_code error;
    const auto size = std::filesystem::file_size(journal_path, error);
    if (error || size == 0) {
        std::cerr << "Could not get the size of the recorded journal.\n";
        return false;
    }
    std::filesystem::resize_file(journal_path, size - 1, error);
    if (error) {
        std::cerr << "Could not truncate the recorded market sell.\n";
        return false;
    }
    const auto recovered = "Warning: truncated journal tail in " + journal_path.string() +
                           ". Showing the recovered book.\nLast command replayed: 1\nBids (1)\n  10 at 100\nAsks (0)\n";
    return expectReplay(replay_path, journal_path, 0, recovered);
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Expected the paths to rialto_server and rialto_replay.\n";
        return 1;
    }

    const bool passed = rialto::test::withTemporaryJournalPath([&](const std::filesystem::path& path) {
        return testReplayCli(argv[1], argv[2], path);
    });
    return passed ? 0 : 1;
}
