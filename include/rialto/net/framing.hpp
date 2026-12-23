#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "rialto/net/codec.hpp"

namespace rialto::net {

enum class FrameStatus {
    NeedMore,
    InvalidHeader,
    Ready,
};

struct PeekFrameResult {
    FrameStatus status;
    std::size_t frame_size = 0;
};

constexpr PeekFrameResult peekFrame(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < detail::header_size) {
        return {FrameStatus::NeedMore};
    }

    const auto header = decodeHeader(bytes);
    if (!header) {
        return {FrameStatus::InvalidHeader};
    }

    if (bytes.size() < header->total_length) {
        return {FrameStatus::NeedMore};
    }

    return {FrameStatus::Ready, header->total_length};
}

class ReceiveBuffer {
public:
    bool append(std::span<const std::uint8_t> incoming) noexcept {
        if (incoming.size() > storage_.size() - size_) {
            return false;
        }
        if (!incoming.empty()) {
            std::memmove(storage_.data() + size_, incoming.data(), incoming.size());
            size_ += incoming.size();
        }
        return true;
    }

    std::span<const std::uint8_t> bytes() const noexcept {
        return {storage_.data(), size_};
    }

    bool consume(std::size_t count) noexcept {
        if (count > size_) {
            return false;
        }
        size_ -= count;
        if (size_ != 0) {
            std::memmove(storage_.data(), storage_.data() + count, size_);
        }
        return true;
    }

private:
    std::array<std::uint8_t, 1024> storage_{};
    std::size_t size_ = 0;
};

} // namespace rialto::net
