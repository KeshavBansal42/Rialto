#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>

#include "rialto/detail/byte_order.hpp"
#include "rialto/net/codec.hpp"
#include "rialto/types.hpp"

namespace rialto::journal {

// Six magic bytes followed by the big-endian version. V2 adds a big-endian resting-order limit.
inline constexpr std::array<std::uint8_t, 8> file_header_v1{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x01};
inline constexpr std::array<std::uint8_t, 8> file_header_v2{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x02};
inline constexpr std::array<std::uint8_t, 8> file_header_v3{'R', 'I', 'A', 'L', 'T', 'O', 0x00, 0x03};
inline constexpr std::size_t resting_order_limit_size = 8;
// V3 uses one capacity-present byte and three big-endian fields: capacity, minimum, maximum.
inline constexpr std::size_t price_bound_size = 8;
inline constexpr std::size_t v3_settings_size = 1 + resting_order_limit_size + 2 * price_bound_size;

// Big-endian total length (2 bytes), command sequence (8), client ID (8), then the v1 request frame.
// A SUBSCRIBE record also has an 8-byte big-endian snapshot depth after its frame.
inline constexpr std::size_t record_length_size = 2;
inline constexpr std::size_t record_header_size = 18;
inline constexpr std::size_t snapshot_depth_size = 8;
inline constexpr std::array record_sizes{
    record_header_size + net::encodeNewLimit(0, 0, 0, 0).size(),
    record_header_size + net::encodeNewMarket(0, 0, 0).size(),
    record_header_size + net::encodeCancel(0).size(),
    record_header_size + net::encodeSubscribe().size() + snapshot_depth_size,
};
inline constexpr auto max_record_size = std::ranges::max(record_sizes);

class EncodedCommandRecord {
public:
    constexpr std::span<const std::uint8_t> bytes() const noexcept {
        return {storage_.data(), size_};
    }

private:
    friend constexpr EncodedCommandRecord encodeCommandRecord(const EngineCommand&) noexcept;

    std::array<std::uint8_t, max_record_size> storage_{};
    std::size_t size_ = 0;
};

constexpr EncodedCommandRecord encodeCommandRecord(const EngineCommand& command) noexcept {
    EncodedCommandRecord record;
    auto* const start = record.storage_.data();
    const auto write_frame = [start](const auto& frame) {
        return std::copy(frame.begin(), frame.end(), start + record_header_size);
    };
    const auto* end = std::visit([&write_frame](const auto& payload) {
        using Payload = std::decay_t<decltype(payload)>;
        if constexpr (std::is_same_v<Payload, NewLimitFields>) {
            return write_frame(net::encodeNewLimit(payload.order_id, payload.wire_side,
                                                   payload.price_ticks, payload.quantity));
        } else if constexpr (std::is_same_v<Payload, NewMarketFields>) {
            return write_frame(net::encodeNewMarket(payload.order_id, payload.wire_side, payload.quantity));
        } else if constexpr (std::is_same_v<Payload, CancelFields>) {
            return write_frame(net::encodeCancel(payload.order_id));
        } else {
            static_assert(std::is_same_v<Payload, SnapshotRequest>);
            return detail::writeBigEndian(write_frame(net::encodeSubscribe()), payload.depth, snapshot_depth_size);
        }
    }, command.payload);

    record.size_ = static_cast<std::size_t>(end - start);
    auto* field = detail::writeBigEndian(start, record.size_, record_length_size);
    field = detail::writeBigEndian(field, command.command_sequence, 8);
    detail::writeBigEndian(field, command.client_id, 8);
    return record;
}

constexpr std::optional<std::size_t> decodeRecordLength(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() < record_length_size) {
        return std::nullopt;
    }
    const auto length = detail::readBigEndian(bytes.first(record_length_size));
    if (std::ranges::find(record_sizes, length) == record_sizes.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(length);
}

constexpr std::optional<EngineCommand> decodeCommandRecord(std::span<const std::uint8_t> bytes) noexcept {
    if (decodeRecordLength(bytes) != bytes.size()) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(record_header_size);
    const auto frame_header = net::decodeHeader(body);
    if (!frame_header || frame_header->total_length > body.size()) {
        return std::nullopt;
    }
    const auto request = net::decodeRequest(body.first(frame_header->total_length));
    if (!request) {
        return std::nullopt;
    }
    const auto extra = body.subspan(frame_header->total_length);
    const auto payload = std::visit([extra](const auto& request_fields) -> std::optional<CommandPayload> {
        if constexpr (std::is_same_v<std::decay_t<decltype(request_fields)>, net::SubscribeFields>) {
            if (extra.size() != snapshot_depth_size) {
                return std::nullopt;
            }
            const auto depth = detail::readBigEndian(extra);
            if (!std::in_range<std::size_t>(depth)) {
                return std::nullopt;
            }
            return SnapshotRequest{static_cast<std::size_t>(depth)};
        } else {
            if (!extra.empty()) {
                return std::nullopt;
            }
            return request_fields;
        }
    }, *request);
    if (!payload) {
        return std::nullopt;
    }

    return EngineCommand{
        .client_id = detail::readBigEndian(bytes.subspan(10, 8)),
        .command_sequence = detail::readBigEndian(bytes.subspan(2, 8)),
        .payload = *payload,
    };
}

} // namespace rialto::journal
