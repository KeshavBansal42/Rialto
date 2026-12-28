#include <array>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <system_error>
#include <variant>
#include <vector>

#include "rialto/engine.hpp"
#include "rialto/journal/replay.hpp"
#include "rialto/journal/writer.hpp"
#include "journal_test_support.hpp"

namespace {

using rialto::journal::JournalReplayStatus;
using rialto::journal::JournalWriter;
using rialto::journal::replayJournal;

constexpr rialto::EngineCommand buy{1, 1, rialto::NewLimitFields{1, 0, 100, 10}};
constexpr rialto::EngineCommand market_sell{2, 2, rialto::NewMarketFields{1, 1, 4}};

bool testReplaysSameBook(const std::filesystem::path& path) {
    auto writer = JournalWriter::create(path);
    if (!writer) {
        std::cerr << "Could not create the replay test journal.\n";
        return false;
    }

    rialto::Engine original;
    for (const auto& command : std::array{buy, market_sell}) {
        if (!writer->append(command)) {
            std::cerr << "Could not journal command " << command.command_sequence << ".\n";
            return false;
        }
        rialto::processEngineCommand(original, command);
    }
    if (!writer->close()) {
        std::cerr << "Could not close the replay test journal.\n";
        return false;
    }

    const auto original_book = original.snapshot(original.restingOrderCount());
    const auto replayed = replayJournal(path);
    const std::vector<rialto::BookLevel> expected_bids{{100, 6}};
    if (replayed.status != JournalReplayStatus::Complete || replayed.last_command_sequence != 2 ||
        !replayed.book || original_book.bids != expected_bids || !original_book.asks.empty() ||
        replayed.book->bids != original_book.bids || replayed.book->asks != original_book.asks) {
        std::cerr << "Expected both books to contain exactly one bid of 6 at 100 and no asks.\n";
        return false;
    }

    std::error_code error;
    const auto file_size = std::filesystem::file_size(path, error);
    if (error || file_size == 0) {
        std::cerr << "Could not get the journal size before truncating it.\n";
        return false;
    }
    std::filesystem::resize_file(path, file_size - 1, error);
    if (error) {
        std::cerr << "Could not truncate the market sell record.\n";
        return false;
    }

    const auto prefix = replayJournal(path);
    const std::vector<rialto::BookLevel> prefix_bids{{100, 10}};
    if (prefix.status != JournalReplayStatus::TruncatedTail || prefix.last_command_sequence != 1 ||
        !prefix.book || prefix.book->bids != prefix_bids || !prefix.book->asks.empty()) {
        std::cerr << "Expected truncated replay to stop after the buy of 10 at 100.\n";
        return false;
    }
    return true;
}

bool testReplaysSameReplies(const std::filesystem::path& path) {
    constexpr rialto::EngineCommand cancel{1, 3, rialto::CancelFields{1}};
    constexpr rialto::EngineCommand repeat_cancel{1, 4, rialto::CancelFields{1}};
    constexpr std::array commands{buy, market_sell, cancel, repeat_cancel};
    auto writer = JournalWriter::create(path);
    if (!writer) {
        std::cerr << "Could not create the reply comparison journal.\n";
        return false;
    }

    rialto::Engine live_engine;
    std::vector<rialto::EngineReply> live_replies;
    for (const auto& command : commands) {
        if (!writer->append(command)) {
            std::cerr << "Could not journal command " << command.command_sequence << ".\n";
            return false;
        }
        live_replies.push_back(rialto::processEngineCommand(live_engine, command));
    }
    if (!writer->close()) {
        std::cerr << "Could not close the reply comparison journal.\n";
        return false;
    }

    const auto* limit = std::get_if<rialto::AcceptedLimitOrder>(&live_replies[0].result);
    constexpr rialto::LimitOrder expected_buy{{1, 1}, rialto::Side::Buy, 100, 10};
    if (!limit || limit->resting != expected_buy || !limit->trades.empty()) {
        std::cerr << "Expected the buy to rest all 10 at 100.\n";
        return false;
    }

    const auto* market = std::get_if<rialto::AcceptedMarketOrder>(&live_replies[1].result);
    const std::vector<rialto::Trade> expected_trades{{
        .buy_key = {1, 1}, .sell_key = {2, 1}, .quantity = 4, .price = 100, .buy_remaining = 6, .sell_remaining = 0,
    }};
    if (!market || market->trades != expected_trades || market->unfilled != 0) {
        std::cerr << "Expected the market sell to fill 4 at 100 and leave 6 on the bid.\n";
        return false;
    }

    const auto* cancelled = std::get_if<rialto::AcceptedCancelOrder>(&live_replies[2].result);
    if (!cancelled || cancelled->cancelled_quantity != 6) {
        std::cerr << "Expected the first cancel to remove the remaining 6.\n";
        return false;
    }
    const auto* rejection = std::get_if<rialto::OrderRejection>(&live_replies[3].result);
    if (!rejection || static_cast<std::uint16_t>(*rejection) != 3) {
        std::cerr << "Expected the second cancel to be rejected with reason 3.\n";
        return false;
    }

    std::vector<rialto::EngineReply> replayed_replies;
    const auto replayed = replayJournal(path, [&](const rialto::EngineReply& reply) {
        replayed_replies.push_back(reply);
    });
    if (replayed.status != JournalReplayStatus::Complete || replayed.last_command_sequence != 4 ||
        replayed_replies != live_replies) {
        std::cerr << "Expected replay to emit all four live replies in order with the same contents.\n";
        return false;
    }
    if (!live_engine.empty() || !replayed.book || *replayed.book != rialto::BookSnapshot{}) {
        std::cerr << "Expected both the live and replayed books to end empty.\n";
        return false;
    }
    return true;
}

bool testRejectsSequenceGap(const std::filesystem::path& path) {
    auto writer = JournalWriter::create(path);
    auto skipped = market_sell;
    skipped.command_sequence = 3;
    if (!writer || !writer->append(buy) || !writer->append(skipped) || !writer->close()) {
        std::cerr << "Could not write a journal with a missing command sequence.\n";
        return false;
    }

    std::vector<std::uint64_t> observed_sequences;
    const auto replayed = replayJournal(path, [&](const rialto::EngineReply& reply) {
        observed_sequences.push_back(reply.command_sequence);
    });
    if (replayed.status != JournalReplayStatus::NonconsecutiveSequence ||
        replayed.last_command_sequence != 1 || replayed.book || observed_sequences != std::vector<std::uint64_t>{1}) {
        std::cerr << "Expected replay to reject command 3 after command 1.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool replayed = rialto::test::withTemporaryJournalPath(testReplaysSameBook);
    const bool matched_replies = rialto::test::withTemporaryJournalPath(testReplaysSameReplies);
    const bool rejected_gap = rialto::test::withTemporaryJournalPath(testRejectsSequenceGap);
    return replayed && matched_replies && rejected_gap ? 0 : 1;
}
