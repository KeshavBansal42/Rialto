#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace rialto::net {

constexpr std::array<std::uint8_t, 4> encodeHeader(std::uint16_t total_length,
                                                  std::uint8_t type) noexcept {
    constexpr std::uint8_t version = 1;
    return {
        static_cast<std::uint8_t>(total_length >> 8),
        static_cast<std::uint8_t>(total_length & 0xFF),
        version,
        type,
    };
}

namespace detail {

constexpr std::uint8_t* writeBigEndian(std::uint8_t* output, std::uint64_t value,
                                       std::size_t byte_count) noexcept {
    for (std::size_t remaining = byte_count; remaining > 0; --remaining) {
        output[remaining - 1] = static_cast<std::uint8_t>(value & 0xFF);
        value >>= 8;
    }
    return output + byte_count;
}

} // namespace detail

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
