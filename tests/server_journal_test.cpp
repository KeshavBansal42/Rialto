#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <variant>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "journal_test_support.hpp"
#include "server_test_support.hpp"

namespace {

bool testServerJournal(const char* server_path, const std::filesystem::path& journal_path) {
    using namespace rialto::net;
    using rialto::NewLimitFields;
    using rialto::test::expectBytes;
    constexpr std::uint64_t client_id = 1;
    constexpr NewLimitFields valid_buy{7, 0, 100, 10};
    constexpr NewLimitFields invalid_buy{8, 0, 99, 0};

    rialto::test::ServerProcess server(server_path, /*capture_stderr=*/true, journal_path.c_str());
    if (!server.waitForStartup()) {
        std::cerr << "Expected the journal-enabled server to start.\n" << server.readErrors();
        return false;
    }

    const auto client = rialto::test::connectClient();
    if (client.get() == -1 || !expectBytes(client.get(), encodeHello(client_id)) ||
        !sendAll(client.get(), encodeNewLimit(valid_buy.order_id, valid_buy.wire_side,
                                             valid_buy.price_ticks, valid_buy.quantity)) ||
        !expectBytes(client.get(), encodeAccepted(1, 1, valid_buy.order_id)) ||
        !expectBytes(client.get(), encodeRested(1, 2, valid_buy.order_id, valid_buy.quantity))) {
        std::cerr << "Expected the valid buy to be accepted and rest at 100.\n";
        return false;
    }
    if (!sendAll(client.get(), encodeNewLimit(invalid_buy.order_id, invalid_buy.wire_side,
                                             invalid_buy.price_ticks, invalid_buy.quantity)) ||
        !expectBytes(client.get(), encodeRejected(2, 4, invalid_buy.order_id, 1))) {
        std::cerr << "Expected the zero-quantity buy to be rejected with reason 1.\n";
        return false;
    }

    if (!server.interrupt() || !rialto::test::expectEof(client.get()) || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected the journal-enabled server to shut down cleanly on SIGINT.\n" << server.readErrors();
        return false;
    }

    rialto::test::ServerProcess restart(server_path, /*capture_stderr=*/true, journal_path.c_str());
    if (!restart.waitForExitWithStatus(1) ||
        restart.readErrors().find("Could not create journal " + journal_path.string()) == std::string::npos) {
        std::cerr << "Expected startup to fail and report the existing journal path.\n" << restart.readErrors();
        return false;
    }

    std::ifstream file(journal_path, std::ios::binary);
    if (!rialto::test::readJournalHeader(file)) {
        std::cerr << "Expected a complete journal header after shutdown.\n";
        return false;
    }
    std::uint64_t sequence = 1;
    for (const auto& buy : std::array{valid_buy, invalid_buy}) {
        const auto command = rialto::test::readJournalRecord(file);
        const auto* order = command ? std::get_if<NewLimitFields>(&command->payload) : nullptr;
        if (!order || command->command_sequence != sequence || command->client_id != client_id ||
            order->order_id != buy.order_id || order->wire_side != buy.wire_side ||
            order->price_ticks != buy.price_ticks || order->quantity != buy.quantity) {
            std::cerr << "Expected the journal to preserve command " << sequence << " in order.\n";
            return false;
        }
        ++sequence;
    }
    if (file.peek() != std::ifstream::traits_type::eof() || !file.eof() || file.bad()) {
        std::cerr << "Expected the journal to end after the rejected buy.\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    const auto passed = rialto::test::withTemporaryJournalPath([&](const std::filesystem::path& path) {
        return testServerJournal(argv[1], path);
    });
    return passed ? 0 : 1;
}
