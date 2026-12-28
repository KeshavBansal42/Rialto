#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

#include "rialto/engine.hpp"
#include "rialto/journal/reader.hpp"

namespace rialto::journal {

enum class JournalReplayStatus {
    Complete,
    TruncatedTail,
    InvalidHeader,
    InvalidRecord,
    IoError,
    NonconsecutiveSequence,
};

struct JournalReplayResult {
    JournalReplayStatus status;
    std::optional<std::uint64_t> last_command_sequence;
    std::optional<BookSnapshot> book = std::nullopt;
};

[[nodiscard]] inline JournalReplayResult replayJournal(const std::filesystem::path& path) {
    JournalReader reader(path);
    Engine engine;
    std::optional<std::uint64_t> last_sequence;

    for (;;) {
        const auto next = reader.readNext();
        switch (next.status) {
            case JournalReadStatus::EndOfFile:
            case JournalReadStatus::TruncatedTail:
                return {
                    .status = next.status == JournalReadStatus::EndOfFile ? JournalReplayStatus::Complete
                                                                          : JournalReplayStatus::TruncatedTail,
                    .last_command_sequence = last_sequence,
                    .book = engine.snapshot(engine.restingOrderCount()),
                };
            case JournalReadStatus::InvalidHeader:
                return {JournalReplayStatus::InvalidHeader, last_sequence};
            case JournalReadStatus::InvalidRecord:
                return {JournalReplayStatus::InvalidRecord, last_sequence};
            case JournalReadStatus::IoError:
                return {JournalReplayStatus::IoError, last_sequence};
            case JournalReadStatus::Command:
                break;
        }

        const auto& command = *next.command;
        const auto sequence = command.command_sequence;
        if (last_sequence && (sequence <= *last_sequence || sequence - *last_sequence != 1)) {
            return {JournalReplayStatus::NonconsecutiveSequence, last_sequence};
        }

        processEngineCommand(engine, command);
        last_sequence = sequence;
    }
}

} // namespace rialto::journal
