#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>
#include <variant>

#include "rialto/journal/codec.hpp"
#include "rialto/journal/writer.hpp"

namespace {

bool testWritesCommandsInOrder(const std::filesystem::path& path) {
    using rialto::EngineCommand;
    using rialto::NewLimitFields;
    using rialto::journal::JournalWriter;

    constexpr std::array commands{
        EngineCommand{.client_id = 2, .command_sequence = 42, .payload = NewLimitFields{7, 0, 100, 10}},
        EngineCommand{.client_id = 3, .command_sequence = 43, .payload = NewLimitFields{8, 1, 101, 5}},
    };
    auto writer = JournalWriter::create(path);
    if (!writer || !writer->append(commands[0]) || !writer->append(commands[1]) || !writer->close()) {
        std::cerr << "Could not write and close the two-command journal.\n";
        return false;
    }
    if (JournalWriter::create(path)) {
        std::cerr << "Creating a journal over an existing file should fail.\n";
        return false;
    }

    std::ifstream file(path, std::ios::binary);
    constexpr std::array<std::uint8_t, 8> expected_header{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x01};
    std::array<std::uint8_t, expected_header.size()> header{};
    if (!file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size())) ||
        header != expected_header) {
        std::cerr << "Expected the journal file to begin with the version 1 header.\n";
        return false;
    }

    for (const auto& command : commands) {
        rialto::journal::NewLimitRecordBytes bytes{};
        if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
            std::cerr << "Could not read journal record for command " << command.command_sequence << ".\n";
            return false;
        }

        const auto decoded = rialto::journal::decodeCommandRecord(bytes);
        if (!decoded || decoded->command_sequence != command.command_sequence || decoded->client_id != command.client_id) {
            std::cerr << "Expected the original sequence and client for command " << command.command_sequence << ".\n";
            return false;
        }
        const auto* order = std::get_if<NewLimitFields>(&decoded->payload);
        const auto& expected = std::get<NewLimitFields>(command.payload);
        if (!order || order->order_id != expected.order_id || order->wire_side != expected.wire_side ||
            order->price_ticks != expected.price_ticks || order->quantity != expected.quantity) {
            std::cerr << "Expected all order fields to survive for command " << command.command_sequence << ".\n";
            return false;
        }
    }
    if (file.peek() != std::ifstream::traits_type::eof() || !file.eof() || file.bad()) {
        std::cerr << "Expected the journal to end after command 43.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    auto directory = (std::filesystem::temp_directory_path() / "rialto-journal-XXXXXX").string();
    if (!::mkdtemp(directory.data())) {
        std::perror("mkdtemp");
        return 1;
    }

    const auto passed = testWritesCommandsInOrder(std::filesystem::path(directory) / "commands.bin");
    std::error_code cleanup_error;
    std::filesystem::remove_all(directory, cleanup_error);
    if (cleanup_error) {
        std::cerr << "Could not remove the temporary journal directory.\n";
        return 1;
    }
    return passed ? 0 : 1;
}
