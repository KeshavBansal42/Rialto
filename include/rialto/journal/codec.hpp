#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>

#include "rialto/detail/byte_order.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/types.hpp"

namespace rialto::journal {

// Six magic bytes followed by the big-endian format version.
inline constexpr std::array<std::uint8_t, 8> file_header{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x01};

// Big-endian total length (2 bytes), command sequence (8), client ID (8), then the v1 request frame.
inline constexpr std::size_t record_header_size = 18;
inline constexpr auto new_limit_record_size = record_header_size + net::encodeNewLimit(0, 0, 0, 0).size();
using NewLimitRecordBytes = std::array<std::uint8_t, new_limit_record_size>;

constexpr std::optional<NewLimitRecordBytes> encodeCommandRecord(const EngineCommand& command) noexcept {
    const auto* order = std::get_if<NewLimitFields>(&command.payload);
    if (!order) {
        return std::nullopt;
    }

    const auto frame = net::encodeNewLimit(order->order_id, order->wire_side, order->price_ticks, order->quantity);
    NewLimitRecordBytes record{};
    auto* field = detail::writeBigEndian(record.data(), record.size(), 2);
    field = detail::writeBigEndian(field, command.command_sequence, 8);
    field = detail::writeBigEndian(field, command.client_id, 8);
    std::copy(frame.begin(), frame.end(), field);
    return record;
}

constexpr std::optional<EngineCommand> decodeCommandRecord(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() != new_limit_record_size || detail::readBigEndian(bytes.first(2)) != bytes.size()) {
        return std::nullopt;
    }

    const auto order = net::decodeNewLimit(bytes.subspan(record_header_size));
    if (!order) {
        return std::nullopt;
    }

    return EngineCommand{
        .client_id = detail::readBigEndian(bytes.subspan(10, 8)),
        .command_sequence = detail::readBigEndian(bytes.subspan(2, 8)),
        .payload = *order,
    };
}

} // namespace rialto::journal
