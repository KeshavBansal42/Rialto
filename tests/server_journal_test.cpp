#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <variant>
#include <vector>

#include "rialto/journal/replay.hpp"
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

    rialto::test::ServerProcess server(server_path, /*capture_stderr=*/true, {"--journal", journal_path.c_str()});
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

    rialto::test::ServerProcess restart(server_path, /*capture_stderr=*/true, {"--journal", journal_path.c_str()});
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

bool testServerReplaysCapacityLimit(const char* server_path, const std::filesystem::path& journal_path) {
    using namespace rialto::net;
    using rialto::test::expectBytes;
    constexpr std::uint64_t first_buy = 11;
    constexpr std::uint64_t second_buy = 12;
    constexpr std::uint64_t third_buy = 13;
    const auto third_order = encodeNewLimit(third_buy, 0, 101, 7);

    rialto::test::ServerProcess server(server_path, /*capture_stderr=*/true,
                                       {"--max-resting-orders", "2", "--journal", journal_path.c_str()});
    if (!server.waitForStartup()) {
        std::cerr << "Expected the server with capacity 2 to start.\n" << server.readErrors();
        return false;
    }
    const auto client = rialto::test::connectClient();
    if (client.get() == -1 || !expectBytes(client.get(), encodeHello(1)) ||
        !sendAll(client.get(), encodeNewLimit(first_buy, 0, 100, 10)) ||
        !expectBytes(client.get(), encodeAccepted(1, 1, first_buy)) ||
        !expectBytes(client.get(), encodeRested(1, 2, first_buy, 10)) ||
        !sendAll(client.get(), encodeNewLimit(second_buy, 0, 99, 5)) ||
        !expectBytes(client.get(), encodeAccepted(2, 4, second_buy)) ||
        !expectBytes(client.get(), encodeRested(2, 5, second_buy, 5))) {
        std::cerr << "Expected both buys to rest and use all available slots.\n";
        return false;
    }
    if (!sendAll(client.get(), third_order) || !expectBytes(client.get(), encodeRejected(3, 7, third_buy, 4))) {
        std::cerr << "Expected reason 4 for the third buy.\n";
        return false;
    }
    if (!sendAll(client.get(), encodeCancel(first_buy)) ||
        !expectBytes(client.get(), encodeCancelled(4, 8, first_buy, 10, 6)) ||
        !sendAll(client.get(), third_order) || !expectBytes(client.get(), encodeAccepted(5, 10, third_buy)) ||
        !expectBytes(client.get(), encodeRested(5, 11, third_buy, 7))) {
        std::cerr << "Expected the cancel to free a slot and the retry with the same ID to rest.\n";
        return false;
    }
    constexpr std::uint64_t watermark = 12;
    if (!sendAll(client.get(), encodeSubscribe()) || !expectBytes(client.get(), encodeSnapBegin(watermark)) ||
        !expectBytes(client.get(), encodeSnapLevel(0, 101, 7)) ||
        !expectBytes(client.get(), encodeSnapLevel(0, 99, 5)) ||
        !expectBytes(client.get(), encodeSnapEnd(watermark))) {
        std::cerr << "Expected the live book to contain only the two remaining buys.\n";
        return false;
    }
    if (!server.interrupt() || !rialto::test::expectEof(client.get()) || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected SIGINT to stop the server and flush the capacity journal.\n" << server.readErrors();
        return false;
    }

    constexpr std::array<std::uint8_t, 16> expected_header{
        'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x02,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    };
    std::ifstream file(journal_path, std::ios::binary);
    std::array<std::uint8_t, expected_header.size()> header{};
    if (!file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size())) ||
        header != expected_header) {
        std::cerr << "Expected the v2 journal header to record capacity 2.\n";
        return false;
    }

    std::vector<rialto::EngineReply> replies;
    const auto replayed = rialto::journal::replayJournal(journal_path, [&](const rialto::EngineReply& reply) {
        replies.push_back(reply);
    });
    const rialto::BookSnapshot expected_book{{{101, 7}, {99, 5}}, {}};
    if (replayed.status != rialto::journal::JournalReplayStatus::Complete || replayed.last_command_sequence != 6 ||
        replies.size() != 6 || replayed.book != expected_book) {
        std::cerr << "Expected replay to produce all six replies and the same two resting buys.\n";
        return false;
    }
    if (replies[2].command_sequence != 3 || replies[2].client_id != 1 || replies[2].order_id != third_buy ||
        replies[2].result != rialto::EngineCommandResult{rialto::OrderRejection::CapacityReached}) {
        std::cerr << "Expected replay to reproduce the live capacity rejection for the third buy.\n";
        return false;
    }
    const auto* retried = std::get_if<rialto::AcceptedLimitOrder>(&replies[4].result);
    constexpr rialto::LimitOrder expected_retry{{1, third_buy}, rialto::Side::Buy, 101, 7};
    if (!retried || retried->resting != expected_retry) {
        std::cerr << "Expected replay to rest the retry with the same order ID.\n";
        return false;
    }
    return true;
}

bool testServerReplaysPriceBounds(const char* server_path, const std::filesystem::path& journal_path) {
    using namespace rialto::net;
    using rialto::test::expectBytes;
    rialto::test::ServerProcess server(server_path, /*capture_stderr=*/true,
                                      {"--min-price", "100", "--max-price", "200", "--max-resting-orders", "3",
                                       "--journal", journal_path.c_str()});
    if (!server.waitForStartup()) {
        std::cerr << "Expected the server with price bounds 100 to 200 to start.\n" << server.readErrors();
        return false;
    }
    const auto client = rialto::test::connectClient();
    const int fd = client.get();
    if (fd == -1 || !expectBytes(fd, encodeHello(1)) ||
        !sendAll(fd, encodeNewLimit(1, 0, 100, 10)) || !expectBytes(fd, encodeAccepted(1, 1, 1)) ||
        !expectBytes(fd, encodeRested(1, 2, 1, 10)) ||
        !sendAll(fd, encodeNewLimit(2, 0, 200, 5)) || !expectBytes(fd, encodeAccepted(2, 4, 2)) ||
        !expectBytes(fd, encodeRested(2, 5, 2, 5))) {
        std::cerr << "Expected both buys at the price bounds to rest.\n";
        return false;
    }
    if (!sendAll(fd, encodeNewLimit(3, 0, 99, 7)) || !expectBytes(fd, encodeRejected(3, 7, 3, 1)) ||
        !sendAll(fd, encodeNewLimit(4, 0, 201, 7)) || !expectBytes(fd, encodeRejected(4, 8, 4, 1)) ||
        !sendAll(fd, encodeSubscribe()) || !expectBytes(fd, encodeSnapBegin(8)) ||
        !expectBytes(fd, encodeSnapLevel(0, 200, 5)) || !expectBytes(fd, encodeSnapLevel(0, 100, 10)) ||
        !expectBytes(fd, encodeSnapEnd(8))) {
        std::cerr << "Expected both out-of-range buys to get reason 1 and leave only the original bids.\n";
        return false;
    }
    if (!sendAll(fd, encodeNewLimit(3, 0, 150, 7)) || !expectBytes(fd, encodeAccepted(6, 9, 3)) ||
        !expectBytes(fd, encodeRested(6, 10, 3, 7)) || !expectBytes(fd, encodeLevel(11, 0, 150, 7)) ||
        !sendAll(fd, encodeNewLimit(5, 0, 160, 1)) || !expectBytes(fd, encodeRejected(7, 12, 5, 4))) {
        std::cerr << "Expected the retry at 150 to fill the last resting order slot.\n";
        return false;
    }
    if (!server.interrupt() || !rialto::test::expectEof(fd) || !server.waitForSuccessfulExit()) {
        std::cerr << "Expected SIGINT to stop the server and flush the price bounds journal.\n" << server.readErrors();
        return false;
    }

    std::vector<rialto::EngineReply> replies;
    const auto replayed = rialto::journal::replayJournal(journal_path, [&](const rialto::EngineReply& reply) {
        replies.push_back(reply);
    });
    const rialto::BookSnapshot before_retry{{{200, 5}, {100, 10}}, {}};
    const rialto::BookSnapshot expected_book{{{200, 5}, {150, 7}, {100, 10}}, {}};
    if (replayed.status != rialto::journal::JournalReplayStatus::Complete || replayed.last_command_sequence != 7 ||
        replies.size() != 7 || replayed.book != expected_book) {
        std::cerr << "Expected replay to produce all seven replies and the same three resting bids.\n";
        return false;
    }
    constexpr rialto::EngineCommandResult invalid_order{rialto::OrderRejection::InvalidOrder};
    constexpr rialto::EngineCommandResult capacity_reached{rialto::OrderRejection::CapacityReached};
    if (replies[2].command_sequence != 3 || replies[2].order_id != 3 || replies[2].result != invalid_order ||
        replies[3].command_sequence != 4 || replies[3].order_id != 4 || replies[3].result != invalid_order ||
        replies[4].result != rialto::EngineCommandResult{before_retry} ||
        replies[6].order_id != 5 || replies[6].result != capacity_reached) {
        std::cerr << "Expected replay to reproduce the price rejections, unchanged snapshot, and capacity rejection.\n";
        return false;
    }
    const auto* retried = std::get_if<rialto::AcceptedLimitOrder>(&replies[5].result);
    constexpr rialto::LimitOrder expected_retry{{1, 3}, rialto::Side::Buy, 150, 7};
    if (!retried || retried->resting != expected_retry) {
        std::cerr << "Expected replay to rest order 3 at 150.\n";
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

    const bool journal_passed = rialto::test::withTemporaryJournalPath([&](const std::filesystem::path& path) {
        return testServerJournal(argv[1], path);
    });
    const bool capacity_passed = rialto::test::withTemporaryJournalPath([&](const std::filesystem::path& path) {
        return testServerReplaysCapacityLimit(argv[1], path);
    });
    const bool price_bounds_passed = rialto::test::withTemporaryJournalPath([&](const std::filesystem::path& path) {
        return testServerReplaysPriceBounds(argv[1], path);
    });
    return journal_passed && capacity_passed && price_bounds_passed ? 0 : 1;
}
