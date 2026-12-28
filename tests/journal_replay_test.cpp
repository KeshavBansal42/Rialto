#include <array>
#include <filesystem>
#include <iostream>
#include <system_error>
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

bool testRejectsSequenceGap(const std::filesystem::path& path) {
    auto writer = JournalWriter::create(path);
    auto skipped = market_sell;
    skipped.command_sequence = 3;
    if (!writer || !writer->append(buy) || !writer->append(skipped) || !writer->close()) {
        std::cerr << "Could not write a journal with a missing command sequence.\n";
        return false;
    }

    const auto replayed = replayJournal(path);
    if (replayed.status != JournalReplayStatus::NonconsecutiveSequence ||
        replayed.last_command_sequence != 1 || replayed.book) {
        std::cerr << "Expected replay to reject command 3 after command 1.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool replayed = rialto::test::withTemporaryJournalPath(testReplaysSameBook);
    const bool rejected_gap = rialto::test::withTemporaryJournalPath(testRejectsSequenceGap);
    return replayed && rejected_gap ? 0 : 1;
}
