#pragma once

#include <cstddef>
#include <cstdint>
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

} // namespace rialto::net
