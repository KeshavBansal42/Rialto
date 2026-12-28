#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>

#include "rialto/journal/codec.hpp"

namespace rialto::journal {

class JournalWriter {
public:
    [[nodiscard]] static std::optional<JournalWriter> create(
        const std::filesystem::path& path, std::optional<std::size_t> resting_order_limit = std::nullopt) {
        JournalWriter writer(std::fopen(path.c_str(), "wbx"), resting_order_limit);
        if (!writer.file_ || !writer.writeBytes(resting_order_limit ? file_header_v2 : file_header_v1)) {
            return std::nullopt;
        }
        if (resting_order_limit) {
            std::array<std::uint8_t, resting_order_limit_size> bytes{};
            detail::writeBigEndian(bytes.data(), *resting_order_limit, bytes.size());
            if (!writer.writeBytes(bytes)) {
                return std::nullopt;
            }
        }
        return writer;
    }

    std::optional<std::size_t> restingOrderLimit() const noexcept { return resting_order_limit_; }

    [[nodiscard]] bool append(const EngineCommand& command) noexcept {
        if (!file_ || failed_) {
            return false;
        }
        const auto record = encodeCommandRecord(command);
        return writeBytes(record.bytes());
    }

    // Call close to check the result of flushing buffered records.
    [[nodiscard]] bool close() noexcept {
        if (file_ && std::fclose(file_.release()) != 0) {
            failed_ = true;
        }
        return !failed_;
    }

private:
    struct CloseFile {
        void operator()(std::FILE* file) const noexcept { std::fclose(file); }
    };

    JournalWriter(std::FILE* file, std::optional<std::size_t> resting_order_limit) noexcept
        : file_(file), resting_order_limit_(resting_order_limit) {}

    bool writeBytes(std::span<const std::uint8_t> bytes) noexcept {
        const auto written = std::fwrite(bytes.data(), 1, bytes.size(), file_.get());
        failed_ = written != bytes.size() || std::ferror(file_.get()) != 0;
        return !failed_;
    }

    std::unique_ptr<std::FILE, CloseFile> file_;
    std::optional<std::size_t> resting_order_limit_;
    bool failed_ = false;
};

} // namespace rialto::journal
