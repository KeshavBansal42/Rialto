#include <array>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <utility>

#include "rialto/net/codec.hpp"
#include "rialto/net/socket_io.hpp"
#include "server_test_support.hpp"

namespace {

using namespace rialto::net;
using rialto::test::readBytes;
using LevelKey = std::pair<std::uint8_t, std::uint64_t>;
using SubscriberBook = std::map<LevelKey, std::uint64_t>;

std::optional<SubscriberBook> readSingleLevelSnapshot(int fd, std::uint64_t watermark) {
    std::array<std::uint8_t, detail::snapshot_marker_frame_size> marker_frame;
    std::array<std::uint8_t, detail::snap_level_frame_size> level_frame;
    if (!readBytes(fd, marker_frame) || decodeSnapBegin(marker_frame) != watermark ||
        !readBytes(fd, level_frame) || !readBytes(fd, marker_frame) || decodeSnapEnd(marker_frame) != watermark) {
        return std::nullopt;
    }

    const auto level = decodeSnapLevel(level_frame);
    if (!level) {
        return std::nullopt;
    }
    return SubscriberBook{{{level->wire_side, level->price_ticks}, level->aggregate_quantity}};
}

bool readAndApplyLevel(int fd, SubscriberBook& book, const LevelFields& expected) {
    std::array<std::uint8_t, detail::level_frame_size> frame;
    if (!readBytes(fd, frame)) {
        return false;
    }
    const auto level = decodeLevel(frame);
    if (!level || level->event_sequence != expected.event_sequence || level->wire_side != expected.wire_side ||
        level->price_ticks != expected.price_ticks || level->aggregate_quantity != expected.aggregate_quantity) {
        return false;
    }

    const LevelKey key{level->wire_side, level->price_ticks};
    if (level->aggregate_quantity == 0) {
        book.erase(key);
    } else {
        book.insert_or_assign(key, level->aggregate_quantity);
    }
    return true;
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Expected the path to rialto_server.\n";
        return 1;
    }

    rialto::test::ServerProcess server(argv[1]);
    if (!server.waitForStartup()) {
        std::cerr << "The test server did not announce that it was listening.\n";
        return 1;
    }

    using rialto::test::expectBytes;
    constexpr std::uint64_t buy_id = 1;
    constexpr std::uint64_t sell_id = 2;
    const auto buyer = rialto::test::connectClient();
    if (buyer.get() == -1 || !expectBytes(buyer.get(), encodeHello(1)) ||
        !sendAll(buyer.get(), encodeNewLimit(buy_id, 0, 100, 4)) ||
        !expectBytes(buyer.get(), encodeAccepted(1, 1, buy_id)) ||
        !expectBytes(buyer.get(), encodeRested(1, 2, buy_id, 4))) {
        std::cerr << "Expected a buy of 4 to rest at 100.\n";
        return 1;
    }

    const auto subscriber = rialto::test::connectClient();
    if (subscriber.get() == -1 || !expectBytes(subscriber.get(), encodeHello(2)) ||
        !sendAll(subscriber.get(), encodeSubscribe())) {
        std::cerr << "Expected the second client to connect and subscribe.\n";
        return 1;
    }
    auto subscriber_book = readSingleLevelSnapshot(subscriber.get(), 3);
    const SubscriberBook expected_initial_book{{{0, 100}, 4}};
    if (!subscriber_book || *subscriber_book != expected_initial_book) {
        std::cerr << "Expected the snapshot to build a book with only bid 4 at 100.\n";
        return 1;
    }

    constexpr std::uint64_t sell_command = 3;
    constexpr std::uint64_t trade_id = 5;
    if (!sendAll(subscriber.get(), encodeNewLimit(sell_id, 1, 100, 6)) ||
        !expectBytes(subscriber.get(), encodeAccepted(sell_command, 4, sell_id)) ||
        !expectBytes(buyer.get(), encodeFill(sell_command, 5, buy_id, trade_id, 100, 4, 0)) ||
        !expectBytes(subscriber.get(), encodeFill(sell_command, 6, sell_id, trade_id, 100, 4, 2)) ||
        !expectBytes(subscriber.get(), encodeTrade(7, 100, 4)) ||
        !expectBytes(subscriber.get(), encodeRested(sell_command, 8, sell_id, 2))) {
        std::cerr << "Expected the limit sell to report a trade of 4 at 100 and rest its remaining 2.\n";
        return 1;
    }
    constexpr std::uint64_t ask_update_sequence = 10;
    if (!readAndApplyLevel(subscriber.get(), *subscriber_book, {9, 0, 100, 0}) ||
        !readAndApplyLevel(subscriber.get(), *subscriber_book, {ask_update_sequence, 1, 100, 2})) {
        std::cerr << "Expected the subscriber to receive bid 0 at 100 followed by ask 2 at 100.\n";
        return 1;
    }

    if (!sendAll(subscriber.get(), encodeSubscribe())) {
        std::cerr << "Could not request a fresh snapshot after applying the updates.\n";
        return 1;
    }
    const auto fresh_book = readSingleLevelSnapshot(subscriber.get(), ask_update_sequence);
    const SubscriberBook expected_final_book{{{1, 100}, 2}};
    if (!fresh_book || *fresh_book != expected_final_book || *subscriber_book != *fresh_book) {
        std::cerr << "Expected the rebuilt book and fresh snapshot to contain only ask 2 at 100.\n";
        return 1;
    }

    if (!server.interrupt() || !server.waitForSuccessfulExit() ||
        !rialto::test::expectEof(buyer.get()) || !rialto::test::expectEof(subscriber.get())) {
        std::cerr << "Expected clean shutdown with no extra frames on either connection.\n";
        return 1;
    }
    return 0;
}
