#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <system_error>
#include <type_traits>
#include <variant>

#include "rialto/journal/reader.hpp"
#include "rialto/journal/writer.hpp"
#include "journal_test_support.hpp"

namespace {

using rialto::CancelFields;
using rialto::CommandPayload;
using rialto::EngineCommand;
using rialto::NewLimitFields;
using rialto::NewMarketFields;
using rialto::SnapshotRequest;
using rialto::journal::JournalReader;
using rialto::journal::JournalReadStatus;
using rialto::journal::JournalWriter;

bool samePayload(const CommandPayload& actual, const CommandPayload& expected) {
    return std::visit([&actual](const auto& fields) {
        using Payload = std::decay_t<decltype(fields)>;
        const auto* decoded = std::get_if<Payload>(&actual);
        if (!decoded) {
            return false;
        }
        if constexpr (std::is_same_v<Payload, NewLimitFields>) {
            return decoded->order_id == fields.order_id && decoded->wire_side == fields.wire_side &&
                   decoded->price_ticks == fields.price_ticks && decoded->quantity == fields.quantity;
        } else if constexpr (std::is_same_v<Payload, NewMarketFields>) {
            return decoded->order_id == fields.order_id && decoded->wire_side == fields.wire_side &&
                   decoded->quantity == fields.quantity;
        } else if constexpr (std::is_same_v<Payload, CancelFields>) {
            return decoded->order_id == fields.order_id;
        } else {
            return decoded->depth == fields.depth;
        }
    }, expected);
}

bool expectCommands(const std::filesystem::path& path, std::span<const EngineCommand> commands,
                    JournalReadStatus expected_end) {
    JournalReader reader(path);
    for (const auto& expected : commands) {
        const auto next = reader.readNext();
        if (next.status != JournalReadStatus::Command || !next.command ||
            next.command->command_sequence != expected.command_sequence || next.command->client_id != expected.client_id ||
            !samePayload(next.command->payload, expected.payload)) {
            std::cerr << "Expected every field of journal command " << expected.command_sequence << " in order.\n";
            return false;
        }
    }

    const auto end = reader.readNext();
    if (end.status != expected_end || end.command) {
        std::cerr << "Expected final journal status " << static_cast<int>(expected_end)
                  << " but got " << static_cast<int>(end.status) << ".\n";
        return false;
    }
    return true;
}

bool testReadsCompleteJournalAndTruncatedTail(const std::filesystem::path& path) {
    constexpr std::array commands{
        EngineCommand{.client_id = 2, .command_sequence = 42, .payload = NewLimitFields{7, 0, 100, 10}},
        EngineCommand{.client_id = 3, .command_sequence = 43, .payload = NewMarketFields{8, 1, 4}},
        EngineCommand{.client_id = 2, .command_sequence = 44, .payload = CancelFields{7}},
        EngineCommand{.client_id = 4, .command_sequence = 45, .payload = SnapshotRequest{4097}},
    };
    auto writer = JournalWriter::create(path);
    if (!writer) {
        std::cerr << "Could not create the mixed-command journal.\n";
        return false;
    }
    for (const auto& command : commands) {
        if (!writer->append(command)) {
            std::cerr << "Could not append command " << command.command_sequence << " to the journal.\n";
            return false;
        }
    }
    if (!writer->close()) {
        std::cerr << "Could not close the mixed-command journal.\n";
        return false;
    }
    if (JournalWriter::create(path)) {
        std::cerr << "Creating a journal over an existing file should fail.\n";
        return false;
    }

    if (!expectCommands(path, commands, JournalReadStatus::EndOfFile)) {
        return false;
    }

    std::error_code error;
    const auto file_size = std::filesystem::file_size(path, error);
    if (error) {
        std::cerr << "Could not get the temporary journal size.\n";
        return false;
    }
    std::filesystem::resize_file(path, file_size - 1, error);
    if (error) {
        std::cerr << "Could not truncate the body of the last journal record.\n";
        return false;
    }
    const auto complete_prefix = std::span{commands}.first(3);
    if (!expectCommands(path, complete_prefix, JournalReadStatus::TruncatedTail)) {
        return false;
    }

    const auto last_record = rialto::journal::encodeCommandRecord(commands.back());
    std::filesystem::resize_file(path, file_size - last_record.bytes().size() + 1, error);
    if (error) {
        std::cerr << "Could not truncate the length of the last journal record.\n";
        return false;
    }
    if (!expectCommands(path, complete_prefix, JournalReadStatus::TruncatedTail)) {
        return false;
    }

    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(-1, std::ios::end);
    constexpr std::array<char, 2> invalid_length{0, 31};
    file.write(invalid_length.data(), static_cast<std::streamsize>(invalid_length.size()));
    file.close();
    if (!file) {
        std::cerr << "Could not write an invalid journal record length.\n";
        return false;
    }
    return expectCommands(path, complete_prefix, JournalReadStatus::InvalidRecord);
}

bool testRejectsInvalidJournalHeaders(const std::filesystem::path& path) {
    if (!expectCommands(path, {}, JournalReadStatus::IoError)) {
        return false;
    }
    // Version 2 requires eight more bytes for the capacity. Version 3 is unsupported.
    for (const char version : {char{2}, char{3}}) {
        std::ofstream file(path, std::ios::binary);
        const std::array<char, 8> header{'R', 'I', 'A', 'L', 'T', 'O', 0, version};
        file.write(header.data(), static_cast<std::streamsize>(header.size()));
        file.close();
        if (!file || !expectCommands(path, {}, JournalReadStatus::InvalidHeader)) {
            std::cerr << "Expected the invalid journal header to be rejected.\n";
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    const bool reads_commands = rialto::test::withTemporaryJournalPath(testReadsCompleteJournalAndTruncatedTail);
    const bool rejects_headers = rialto::test::withTemporaryJournalPath(testRejectsInvalidJournalHeaders);
    return reads_commands && rejects_headers ? 0 : 1;
}
