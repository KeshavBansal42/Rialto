#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace rialto::detail {

constexpr std::uint8_t* writeBigEndian(std::uint8_t* output, std::uint64_t value,
                                       std::size_t byte_count) noexcept {
    for (std::size_t remaining = byte_count; remaining > 0; --remaining) {
        output[remaining - 1] = static_cast<std::uint8_t>(value & 0xFF);
        value >>= 8;
    }
    return output + byte_count;
}

constexpr std::uint64_t readBigEndian(std::span<const std::uint8_t> bytes) noexcept {
    std::uint64_t value = 0;
    for (const auto byte : bytes) {
        value = (value << 8) | byte;
    }
    return value;
}

} // namespace rialto::detail
