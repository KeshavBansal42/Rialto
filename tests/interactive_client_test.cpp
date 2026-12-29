#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <sys/wait.h>
#include <unistd.h>

#include "server_test_support.hpp"

namespace {

struct CloseFile {
    void operator()(std::FILE* file) const { std::fclose(file); }
};

std::optional<std::string> runInteractiveClient(const char* path, const char* commands,
                                                const char* tick_size_cents = nullptr) {
    const std::unique_ptr<std::FILE, CloseFile> input(std::tmpfile());
    const std::unique_ptr<std::FILE, CloseFile> output(std::tmpfile());
    if (!input || !output || std::fputs(commands, input.get()) == EOF || std::fseek(input.get(), 0, SEEK_SET) != 0) {
        std::cerr << "Could not prepare interactive client input and output.\n";
        return std::nullopt;
    }

    const auto client = ::fork();
    if (client == -1) {
        std::perror("fork");
        return std::nullopt;
    }
    if (client == 0) {
        const int input_fd = ::fileno(input.get());
        const int output_fd = ::fileno(output.get());
        if (::dup2(input_fd, STDIN_FILENO) != -1 && ::dup2(output_fd, STDOUT_FILENO) != -1 &&
            ::dup2(output_fd, STDERR_FILENO) != -1) {
            ::close(input_fd);
            ::close(output_fd);
            if (tick_size_cents) {
                ::execl(path, path, "--interactive", "--tick-size-cents", tick_size_cents, static_cast<char*>(nullptr));
            } else {
                ::execl(path, path, "--interactive", static_cast<char*>(nullptr));
            }
        }
        ::_exit(1);
    }

    int status = 0;
    pid_t waited;
    do {
        waited = ::waitpid(client, &status, 0);
    } while (waited == -1 && errno == EINTR);

    std::rewind(output.get());
    std::string transcript;
    std::array<char, 1024> chunk;
    while (const auto count = std::fread(chunk.data(), 1, chunk.size(), output.get())) {
        transcript.append(chunk.data(), count);
    }
    if (waited != client || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        std::cerr << "Expected the interactive client to quit successfully.\n" << transcript;
        return std::nullopt;
    }
    return transcript;
}

bool testInteractiveClient(const char* path) {
    constexpr auto commands = "help\n"
                              "buy 100 0\n"
                              "buy 100 10\n"
                              "subscribe\n"
                              "market sell 4\n"
                              "cancel 1\n"
                              "sell 101 5\n"
                              "market buy 5\n"
                              "market buy 1\n"
                              "cancel 1\n"
                              "subscribe\n"
                              "quit\n";
    const auto output = runInteractiveClient(path, commands);
    if (!output) {
        return false;
    }
    const auto& transcript = *output;
    if (transcript.find("Place a market sell") == std::string::npos ||
        transcript.find("Use buy <price> <quantity>") == std::string::npos) {
        std::cerr << "Expected help and feedback for the invalid buy.\n" << transcript;
        return false;
    }

    constexpr std::string_view expected[] = {
        "Client ID: 1",
        "ACCEPTED order_id=1 command_sequence=1 event_sequence=1",
        "RESTED order_id=1 command_sequence=1 event_sequence=2 remaining=10",
        "SNAP_BEGIN watermark=3",
        "SNAP_LEVEL side=bid price=100 quantity=10",
        "SNAP_END watermark=3",
        "FILL order_id=1 command_sequence=3 event_sequence=5 trade_id=5 price=100 quantity=4 remaining=6",
        "FILL order_id=2 command_sequence=3 event_sequence=6 trade_id=5 price=100 quantity=4 remaining=0",
        "TRADE event_sequence=7 price=100 quantity=4",
        "LEVEL event_sequence=8 side=bid price=100 quantity=6",
        "CANCELLED order_id=1 command_sequence=4 event_sequence=9 cancelled_quantity=6 reason=6",
        "LEVEL event_sequence=10 side=bid price=100 quantity=0",
        "RESTED order_id=3 command_sequence=5 event_sequence=12 remaining=5",
        "LEVEL event_sequence=13 side=ask price=101 quantity=5",
        "TRADE event_sequence=17 price=101 quantity=5",
        "LEVEL event_sequence=18 side=ask price=101 quantity=0",
        "CANCELLED order_id=5 command_sequence=7 event_sequence=20 cancelled_quantity=1 reason=5",
        "REJECTED order_id=1 command_sequence=8 event_sequence=21 reason=3",
        "SNAP_BEGIN watermark=21\nSNAP_END watermark=21",
    };
    std::size_t position = 0;
    for (const auto line : expected) {
        const auto found = transcript.find(line, position);
        if (found == std::string::npos) {
            std::cerr << "Expected interactive output containing " << line << '\n' << transcript;
            return false;
        }
        position = found + line.size();
    }
    return true;
}

bool testInteractiveClientDisplaysSnapshotInDollars(const char* path) {
    const auto output = runInteractiveClient(path, "buy 100 10\nbuy 101 5\nsubscribe\nquit\n", "5");
    if (!output) {
        return false;
    }
    constexpr std::string_view expected_bids = "SNAP_LEVEL side=bid price=$5.05 quantity=5\n"
                                               "SNAP_LEVEL side=bid price=$5.00 quantity=10\n";
    if (output->find(expected_bids) == std::string::npos) {
        std::cerr << "Expected the subscription snapshot to show both bids in dollars.\n" << *output;
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Expected the paths to rialto_server and rialto_client.\n";
        return 1;
    }

    rialto::test::ServerProcess server(argv[1]);
    if (!server.waitForStartup()) {
        std::cerr << "The test server did not announce that it was listening.\n";
        return 1;
    }
    if (!testInteractiveClient(argv[2]) || !testInteractiveClientDisplaysSnapshotInDollars(argv[2])) {
        return 1;
    }
    if (!server.interrupt() || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected the server to shut down successfully.\n";
        return 1;
    }
    return 0;
}
