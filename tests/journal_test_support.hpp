#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <system_error>

#include "rialto/journal/codec.hpp"

namespace rialto::test {

inline bool readJournalHeader(std::ifstream& file) {
    constexpr std::array<std::uint8_t, 8> expected{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x01};
    std::array<std::uint8_t, expected.size()> header{};
    return file.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size())) &&
           header == expected;
}

inline std::optional<EngineCommand> readJournalRecord(std::ifstream& file) {
    std::array<std::uint8_t, journal::max_record_size> storage{};
    const std::span<std::uint8_t> buffer{storage};
    const auto prefix = buffer.first(journal::record_length_size);
    if (!file.read(reinterpret_cast<char*>(prefix.data()), static_cast<std::streamsize>(prefix.size()))) {
        return std::nullopt;
    }
    const auto length = journal::decodeRecordLength(prefix);
    if (!length) {
        return std::nullopt;
    }
    const auto record = buffer.first(*length);
    const auto rest = record.subspan(prefix.size());
    if (!file.read(reinterpret_cast<char*>(rest.data()), static_cast<std::streamsize>(rest.size()))) {
        return std::nullopt;
    }
    return journal::decodeCommandRecord(record);
}

template <typename Test>
bool withTemporaryJournalPath(Test test) {
    auto directory = (std::filesystem::temp_directory_path() / "rialto-journal-XXXXXX").string();
    if (!::mkdtemp(directory.data())) {
        std::perror("mkdtemp");
        return false;
    }

    const bool passed = test(std::filesystem::path(directory) / "commands.bin");
    std::error_code cleanup_error;
    std::filesystem::remove_all(directory, cleanup_error);
    if (cleanup_error) {
        std::cerr << "Could not remove the temporary journal directory.\n";
        return false;
    }
    return passed;
}

} // namespace rialto::test
