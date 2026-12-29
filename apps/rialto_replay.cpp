#include <iostream>
#include <span>
#include <string_view>

#include "rialto/journal/replay.hpp"

namespace {

void printLevels(std::string_view side, std::span<const rialto::BookLevel> levels) {
    std::cout << side << " (" << levels.size() << ")\n";
    for (const auto& level : levels) {
        std::cout << "  " << level.quantity << " at " << level.price << '\n';
    }
}

int reportError(std::string_view path, std::string_view reason) {
    std::cerr << "Error replaying " << path << ": " << reason << ".\n";
    return 1;
}

} // namespace

int main(int argc, char* argv[]) {
    constexpr std::string_view usage = "Usage: rialto_replay <journal_path>\n";
    if (argc != 2) {
        std::cerr << usage;
        return 1;
    }
    const std::string_view path = argv[1];
    if (path == "--help") {
        std::cout << usage;
        return 0;
    }

    using rialto::journal::JournalReplayStatus;
    const auto result = rialto::journal::replayJournal(path);
    switch (result.status) {
        case JournalReplayStatus::Complete:
            break;
        case JournalReplayStatus::OrderPoolAllocationFailed:
            return reportError(path, "could not allocate the recorded resting-order pool");
        case JournalReplayStatus::TruncatedTail:
            std::cerr << "Warning: truncated journal tail in " << path << ". Showing the recovered book.\n";
            break;
        case JournalReplayStatus::InvalidHeader:
            return reportError(path, "invalid journal header or unsupported version");
        case JournalReplayStatus::InvalidRecord:
            return reportError(path, "invalid command record");
        case JournalReplayStatus::IoError:
            return reportError(path, "could not read the journal");
        case JournalReplayStatus::NonconsecutiveSequence:
            return reportError(path, "nonconsecutive command sequence");
    }

    if (result.last_command_sequence) {
        std::cout << "Last command replayed: " << *result.last_command_sequence << '\n';
    } else {
        std::cout << "Commands replayed: 0\n";
    }
    printLevels("Bids", result.book->bids);
    printLevels("Asks", result.book->asks);
    return 0;
}
