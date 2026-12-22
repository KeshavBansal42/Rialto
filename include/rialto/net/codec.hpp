#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace rialto::net {

struct FrameHeader {
    std::uint16_t total_length;
    std::uint8_t version;
    std::uint8_t type;
};

namespace detail {

inline constexpr std::size_t header_size = 4;
inline constexpr std::uint16_t max_frame_size = 256;
inline constexpr std::uint8_t protocol_version = 1;

constexpr std::uint8_t* writeBigEndian(std::uint8_t* output, std::uint64_t value,
                                       std::size_t byte_count) noexcept {
    for (std::size_t remaining = byte_count; remaining > 0; --remaining) {
        output[remaining - 1] = static_cast<std::uint8_t>(value & 0xFF);
        value >>= 8;
    }
    return output + byte_count;
}

} // namespace detail

constexpr std::array<std::uint8_t, detail::header_size> encodeHeader(
    std::uint16_t total_length, std::uint8_t type) noexcept {
    return {
        static_cast<std::uint8_t>(total_length >> 8),
        static_cast<std::uint8_t>(total_length & 0xFF),
        detail::protocol_version,
        type,
    };
}

constexpr std::optional<FrameHeader> decodeHeader(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < detail::header_size) {
        return std::nullopt;
    }

    const auto total_length = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(bytes[0]) << 8) | bytes[1]);
    if (total_length < detail::header_size || total_length > detail::max_frame_size ||
        bytes[2] != detail::protocol_version) {
        return std::nullopt;
    }

    return FrameHeader{total_length, bytes[2], bytes[3]};
}

constexpr std::array<std::uint8_t, 25> encodeNewLimit(
    std::uint64_t order_id, std::uint8_t wire_side, std::uint64_t price_ticks,
    std::uint32_t quantity) noexcept {
    constexpr std::uint16_t frame_size = 25;
    constexpr std::uint8_t new_limit_type = 0x01;
    std::array<std::uint8_t, frame_size> frame{};
    const auto header = encodeHeader(frame_size, new_limit_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    *next_field = wire_side;
    ++next_field;
    next_field = detail::writeBigEndian(next_field, price_ticks, 8);
    detail::writeBigEndian(next_field, quantity, 4);

    return frame;
}

} // namespace rialto::net
