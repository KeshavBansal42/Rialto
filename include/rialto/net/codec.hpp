#pragma once

#include <array>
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

} // namespace rialto::net
