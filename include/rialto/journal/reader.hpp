#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <utility>

#include "rialto/journal/codec.hpp"

namespace rialto::journal {

enum class JournalReadStatus {
    Command,
    EndOfFile,
    TruncatedTail,
    InvalidHeader,
    InvalidRecord,
    IoError,
};

struct JournalReadResult {
    JournalReadStatus status;
    std::optional<EngineCommand> command;
};

class JournalReader {
public:
    explicit JournalReader(const std::filesystem::path& path) : file_(path, std::ios::binary) {
        if (!file_) {
            terminal_status_ = JournalReadStatus::IoError;
            return;
        }

        std::array<std::uint8_t, file_header_v1.size()> header{};
        if (!readBytes(header)) {
            terminal_status_ = reachedEnd() ? JournalReadStatus::InvalidHeader : JournalReadStatus::IoError;
            return;
        }
        if (header == file_header_v1) {
            return;
        }
        if (header == file_header_v3) {
            readV3Settings();
            return;
        }
        if (header != file_header_v2) {
            terminal_status_ = JournalReadStatus::InvalidHeader;
            return;
        }

        std::array<std::uint8_t, resting_order_limit_size> bytes{};
        if (!readBytes(bytes)) {
            terminal_status_ = reachedEnd() ? JournalReadStatus::InvalidHeader : JournalReadStatus::IoError;
            return;
        }
        const auto limit = detail::readBigEndian(bytes);
        if (!std::in_range<std::size_t>(limit)) {
            terminal_status_ = JournalReadStatus::InvalidHeader;
            return;
        }
        resting_order_limit_ = static_cast<std::size_t>(limit);
    }

    std::optional<std::size_t> restingOrderLimit() const noexcept { return resting_order_limit_; }
    PriceBounds priceBounds() const noexcept { return price_bounds_; }

    [[nodiscard]] JournalReadResult readNext() {
        if (terminal_status_) {
            return {*terminal_status_, std::nullopt};
        }

        std::array<std::uint8_t, max_record_size> storage{};
        const std::span<std::uint8_t> buffer{storage};
        const auto prefix = buffer.first(record_length_size);
        if (!readBytes(prefix)) {
            if (!reachedEnd()) {
                return finish(JournalReadStatus::IoError);
            }
            return finish(file_.gcount() == 0 ? JournalReadStatus::EndOfFile : JournalReadStatus::TruncatedTail);
        }

        const auto length = decodeRecordLength(prefix);
        if (!length) {
            return finish(JournalReadStatus::InvalidRecord);
        }
        const auto record = buffer.first(*length);
        if (!readBytes(record.subspan(prefix.size()))) {
            return finish(reachedEnd() ? JournalReadStatus::TruncatedTail : JournalReadStatus::IoError);
        }

        const auto command = decodeCommandRecord(record);
        if (!command) {
            return finish(JournalReadStatus::InvalidRecord);
        }
        return {JournalReadStatus::Command, command};
    }

private:
    void readV3Settings() {
        std::array<std::uint8_t, v3_settings_size> storage{};
        if (!readBytes(storage)) {
            terminal_status_ = reachedEnd() ? JournalReadStatus::InvalidHeader : JournalReadStatus::IoError;
            return;
        }
        const std::span bytes{storage};
        const auto has_capacity = bytes.front();
        const auto capacity = detail::readBigEndian(bytes.subspan(1, resting_order_limit_size));
        const auto bounds = bytes.subspan(1 + resting_order_limit_size);
        const auto minimum = detail::readBigEndian(bounds.first(price_bound_size));
        const auto maximum = detail::readBigEndian(bounds.last(price_bound_size));
        if (has_capacity > 1 || (!has_capacity && capacity != 0) || !std::in_range<std::size_t>(capacity) ||
            !std::in_range<Price>(minimum) || !std::in_range<Price>(maximum) ||
            !PriceBounds::valid(static_cast<Price>(minimum), static_cast<Price>(maximum))) {
            terminal_status_ = JournalReadStatus::InvalidHeader;
            return;
        }
        if (has_capacity) {
            resting_order_limit_ = static_cast<std::size_t>(capacity);
        }
        price_bounds_ = PriceBounds{static_cast<Price>(minimum), static_cast<Price>(maximum)};
    }

    bool readBytes(std::span<std::uint8_t> bytes) {
        return static_cast<bool>(file_.read(reinterpret_cast<char*>(bytes.data()),
                                            static_cast<std::streamsize>(bytes.size())));
    }

    bool reachedEnd() const { return file_.eof() && !file_.bad(); }

    JournalReadResult finish(JournalReadStatus status) {
        terminal_status_ = status;
        return {status, std::nullopt};
    }

    std::ifstream file_;
    std::optional<JournalReadStatus> terminal_status_;
    std::optional<std::size_t> resting_order_limit_;
    PriceBounds price_bounds_;
};

} // namespace rialto::journal
