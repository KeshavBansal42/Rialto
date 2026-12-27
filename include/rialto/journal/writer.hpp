#pragma once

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
    [[nodiscard]] static std::optional<JournalWriter> create(const std::filesystem::path& path) {
        JournalWriter writer(std::fopen(path.c_str(), "wbx"));
        if (!writer.file_ || !writer.writeBytes(file_header)) {
            return std::nullopt;
        }
        return writer;
    }

    [[nodiscard]] bool append(const EngineCommand& command) noexcept {
        if (!file_ || failed_) {
            return false;
        }
        const auto record = encodeCommandRecord(command);
        return record && writeBytes(*record);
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

    explicit JournalWriter(std::FILE* file) noexcept : file_(file) {}

    bool writeBytes(std::span<const std::uint8_t> bytes) noexcept {
        const auto written = std::fwrite(bytes.data(), 1, bytes.size(), file_.get());
        failed_ = written != bytes.size() || std::ferror(file_.get()) != 0;
        return !failed_;
    }

    std::unique_ptr<std::FILE, CloseFile> file_;
    bool failed_ = false;
};

} // namespace rialto::journal
