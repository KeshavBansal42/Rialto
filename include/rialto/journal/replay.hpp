#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <new>
#include <optional>

#include "rialto/engine.hpp"
#include "rialto/journal/reader.hpp"

namespace rialto::journal {

enum class JournalReplayStatus {
    Complete,
    CappedBookAllocationFailed,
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

// The reply reference is valid for the duration of the callback.
[[nodiscard]] inline JournalReplayResult replayJournal(const std::filesystem::path& path,
                                                      const std::function<void(const EngineReply&)>& on_reply = {}) {
    JournalReader reader(path);
    std::optional<Engine> engine;
    try {
        engine.emplace(reader.restingOrderLimit(), reader.priceBounds());
    } catch (const std::bad_alloc&) {
        return {JournalReplayStatus::CappedBookAllocationFailed, std::nullopt};
    }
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
                    .book = engine->snapshot(engine->restingOrderCount()),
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

        const auto reply = processEngineCommand(*engine, command);
        last_sequence = sequence;
        if (on_reply) {
            on_reply(reply);
        }
    }
}

} // namespace rialto::journal
