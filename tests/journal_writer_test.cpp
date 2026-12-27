#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <type_traits>
#include <variant>

#include "rialto/journal/writer.hpp"
#include "journal_test_support.hpp"

namespace {

using rialto::CancelFields;
using rialto::CommandPayload;
using rialto::EngineCommand;
using rialto::NewLimitFields;
using rialto::NewMarketFields;
using rialto::SnapshotRequest;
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

bool testWritesCommandsInOrder(const std::filesystem::path& path) {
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

    std::ifstream file(path, std::ios::binary);
    if (!rialto::test::readJournalHeader(file)) {
        std::cerr << "Expected the journal file to begin with the version 1 header.\n";
        return false;
    }

    for (const auto& command : commands) {
        const auto decoded = rialto::test::readJournalRecord(file);
        if (!decoded || decoded->command_sequence != command.command_sequence || decoded->client_id != command.client_id) {
            std::cerr << "Expected the original sequence and client for command " << command.command_sequence << ".\n";
            return false;
        }
        if (!samePayload(decoded->payload, command.payload)) {
            std::cerr << "Expected all payload fields to survive for command " << command.command_sequence << ".\n";
            return false;
        }
    }
    if (file.peek() != std::ifstream::traits_type::eof() || !file.eof() || file.bad()) {
        std::cerr << "Expected the journal to end after command 45.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    return rialto::test::withTemporaryJournalPath(testWritesCommandsInOrder) ? 0 : 1;
}
