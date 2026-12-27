#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>

#include "rialto/types.hpp"

namespace rialto::net {

struct FrameHeader {
    std::uint16_t total_length;
    std::uint8_t version;
    std::uint8_t type;
};

using ::rialto::NewLimitFields;
using ::rialto::NewMarketFields;
using ::rialto::CancelFields;

struct SubscribeFields {};

using Request = std::variant<NewLimitFields, NewMarketFields, CancelFields, SubscribeFields>;

struct AcceptedFields {
    std::uint64_t command_sequence;
    std::uint64_t event_sequence;
    std::uint64_t order_id;
};

struct RejectedFields {
    std::uint64_t command_sequence;
    std::uint64_t event_sequence;
    std::uint64_t order_id;
    std::uint16_t reason;
};

struct FillFields {
    std::uint64_t command_sequence;
    std::uint64_t event_sequence;
    std::uint64_t order_id;
    std::uint64_t trade_id;
    std::uint64_t price_ticks;
    std::uint32_t quantity;
    std::uint32_t remaining;
};

struct CancelledFields {
    std::uint64_t command_sequence;
    std::uint64_t event_sequence;
    std::uint64_t order_id;
    std::uint32_t cancelled_quantity;
    std::uint16_t reason;
};

struct RestedFields {
    std::uint64_t command_sequence;
    std::uint64_t event_sequence;
    std::uint64_t order_id;
    std::uint32_t remaining;
};

struct LevelFields {
    std::uint64_t event_sequence;
    std::uint8_t wire_side;
    std::uint64_t price_ticks;
    std::uint64_t aggregate_quantity;
};

struct TradeFields {
    std::uint64_t event_sequence;
    std::uint64_t price_ticks;
    std::uint32_t quantity;
};

struct SnapLevelFields {
    std::uint8_t wire_side;
    std::uint64_t price_ticks;
    std::uint64_t aggregate_quantity;
};

namespace detail {

inline constexpr std::size_t header_size = 4;
inline constexpr std::uint16_t max_frame_size = 256;
inline constexpr std::uint8_t protocol_version = 1;
inline constexpr std::uint16_t new_limit_frame_size = 25;
inline constexpr std::uint8_t new_limit_type = 0x01;
inline constexpr std::uint16_t new_market_frame_size = 17;
inline constexpr std::uint8_t new_market_type = 0x02;
inline constexpr std::uint16_t cancel_frame_size = 12;
inline constexpr std::uint8_t cancel_type = 0x03;
inline constexpr std::uint16_t subscribe_frame_size = 4;
inline constexpr std::uint8_t subscribe_type = 0x04;
inline constexpr std::uint16_t hello_frame_size = 12;
inline constexpr std::uint8_t hello_type = 0x80;
inline constexpr std::uint16_t accepted_frame_size = 28;
inline constexpr std::uint8_t accepted_type = 0x81;
inline constexpr std::uint16_t rejected_frame_size = 30;
inline constexpr std::uint8_t rejected_type = 0x82;
inline constexpr std::uint16_t fill_frame_size = 52;
inline constexpr std::uint8_t fill_type = 0x83;
inline constexpr std::uint16_t cancelled_frame_size = 34;
inline constexpr std::uint8_t cancelled_type = 0x84;
inline constexpr std::uint16_t rested_frame_size = 32;
inline constexpr std::uint8_t rested_type = 0x85;
inline constexpr std::uint16_t level_frame_size = 29;
inline constexpr std::uint8_t level_type = 0x90;
inline constexpr std::uint16_t trade_frame_size = 24;
inline constexpr std::uint8_t trade_type = 0x91;
inline constexpr std::uint16_t snapshot_marker_frame_size = 12;
inline constexpr std::uint8_t snap_begin_type = 0x92;
inline constexpr std::uint16_t snap_level_frame_size = 21;
inline constexpr std::uint8_t snap_level_type = 0x93;
inline constexpr std::uint8_t snap_end_type = 0x94;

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

namespace detail {

constexpr bool isExactFrame(std::span<const std::uint8_t> bytes, std::uint16_t expected_size,
                            std::uint8_t expected_type) noexcept {
    if (bytes.size() != expected_size) {
        return false;
    }

    const auto header = decodeHeader(bytes);
    return header && header->total_length == expected_size && header->type == expected_type;
}

constexpr std::array<std::uint8_t, snapshot_marker_frame_size> encodeSnapshotMarker(
    std::uint8_t type, std::uint64_t watermark) noexcept {
    std::array<std::uint8_t, snapshot_marker_frame_size> frame{};
    const auto header = encodeHeader(snapshot_marker_frame_size, type);
    auto* body = std::copy(header.begin(), header.end(), frame.data());
    writeBigEndian(body, watermark, 8);
    return frame;
}

constexpr std::optional<std::uint64_t> decodeSnapshotMarker(
    std::span<const std::uint8_t> bytes, std::uint8_t type) noexcept {
    if (!isExactFrame(bytes, snapshot_marker_frame_size, type)) {
        return std::nullopt;
    }
    return readBigEndian(bytes.subspan(header_size));
}

} // namespace detail

constexpr std::array<std::uint8_t, detail::new_limit_frame_size> encodeNewLimit(
    std::uint64_t order_id, std::uint8_t wire_side, std::uint64_t price_ticks,
    std::uint32_t quantity) noexcept {
    std::array<std::uint8_t, detail::new_limit_frame_size> frame{};
    const auto header = encodeHeader(detail::new_limit_frame_size, detail::new_limit_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    *next_field = wire_side;
    ++next_field;
    next_field = detail::writeBigEndian(next_field, price_ticks, 8);
    detail::writeBigEndian(next_field, quantity, 4);

    return frame;
}

constexpr std::optional<NewLimitFields> decodeNewLimit(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::new_limit_frame_size, detail::new_limit_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return NewLimitFields{
        .order_id = detail::readBigEndian(body.subspan(0, 8)),
        .wire_side = body[8],
        .price_ticks = detail::readBigEndian(body.subspan(9, 8)),
        .quantity = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(17, 4))),
    };
}

constexpr std::array<std::uint8_t, detail::new_market_frame_size> encodeNewMarket(
    std::uint64_t order_id, std::uint8_t wire_side, std::uint32_t quantity) noexcept {
    std::array<std::uint8_t, detail::new_market_frame_size> frame{};
    const auto header = encodeHeader(detail::new_market_frame_size, detail::new_market_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    *next_field = wire_side;
    ++next_field;
    detail::writeBigEndian(next_field, quantity, 4);

    return frame;
}

constexpr std::optional<NewMarketFields> decodeNewMarket(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::new_market_frame_size, detail::new_market_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return NewMarketFields{
        .order_id = detail::readBigEndian(body.subspan(0, 8)),
        .wire_side = body[8],
        .quantity = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(9, 4))),
    };
}

constexpr std::array<std::uint8_t, detail::cancel_frame_size> encodeCancel(
    std::uint64_t order_id) noexcept {
    std::array<std::uint8_t, detail::cancel_frame_size> frame{};
    const auto header = encodeHeader(detail::cancel_frame_size, detail::cancel_type);

    auto* body = std::copy(header.begin(), header.end(), frame.data());
    detail::writeBigEndian(body, order_id, 8);
    return frame;
}

constexpr std::optional<std::uint64_t> decodeCancel(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::cancel_frame_size, detail::cancel_type)) {
        return std::nullopt;
    }

    return detail::readBigEndian(bytes.subspan(detail::header_size));
}

constexpr std::array<std::uint8_t, detail::subscribe_frame_size> encodeSubscribe() noexcept {
    return encodeHeader(detail::subscribe_frame_size, detail::subscribe_type);
}

constexpr bool decodeSubscribe(std::span<const std::uint8_t> bytes) noexcept {
    return detail::isExactFrame(bytes, detail::subscribe_frame_size, detail::subscribe_type);
}

constexpr std::optional<Request> decodeRequest(std::span<const std::uint8_t> bytes) noexcept {
    const auto header = decodeHeader(bytes);
    if (!header) {
        return std::nullopt;
    }

    switch (header->type) {
        case detail::new_limit_type:
            if (const auto fields = decodeNewLimit(bytes)) {
                return Request{*fields};
            }
            break;
        case detail::new_market_type:
            if (const auto fields = decodeNewMarket(bytes)) {
                return Request{*fields};
            }
            break;
        case detail::cancel_type:
            if (const auto order_id = decodeCancel(bytes)) {
                return Request{CancelFields{.order_id = *order_id}};
            }
            break;
        case detail::subscribe_type:
            if (decodeSubscribe(bytes)) {
                return Request{SubscribeFields{}};
            }
            break;
        default:
            break;
    }
    return std::nullopt;
}

constexpr std::array<std::uint8_t, detail::hello_frame_size> encodeHello(
    std::uint64_t client_id) noexcept {
    std::array<std::uint8_t, detail::hello_frame_size> frame{};
    const auto header = encodeHeader(detail::hello_frame_size, detail::hello_type);

    auto* body = std::copy(header.begin(), header.end(), frame.data());
    detail::writeBigEndian(body, client_id, 8);
    return frame;
}

constexpr std::optional<std::uint64_t> decodeHello(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::hello_frame_size, detail::hello_type)) {
        return std::nullopt;
    }

    return detail::readBigEndian(bytes.subspan(detail::header_size));
}

constexpr std::array<std::uint8_t, detail::accepted_frame_size> encodeAccepted(
    std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint64_t order_id) noexcept {
    std::array<std::uint8_t, detail::accepted_frame_size> frame{};
    const auto header = encodeHeader(detail::accepted_frame_size, detail::accepted_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, command_sequence, 8);
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    detail::writeBigEndian(next_field, order_id, 8);
    return frame;
}

constexpr std::optional<AcceptedFields> decodeAccepted(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::accepted_frame_size, detail::accepted_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return AcceptedFields{
        .command_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .event_sequence = detail::readBigEndian(body.subspan(8, 8)),
        .order_id = detail::readBigEndian(body.subspan(16, 8)),
    };
}

constexpr std::array<std::uint8_t, detail::rejected_frame_size> encodeRejected(
    std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint64_t order_id,
    std::uint16_t reason) noexcept {
    std::array<std::uint8_t, detail::rejected_frame_size> frame{};
    const auto header = encodeHeader(detail::rejected_frame_size, detail::rejected_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, command_sequence, 8);
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    detail::writeBigEndian(next_field, reason, 2);
    return frame;
}

constexpr std::optional<RejectedFields> decodeRejected(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::rejected_frame_size, detail::rejected_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return RejectedFields{
        .command_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .event_sequence = detail::readBigEndian(body.subspan(8, 8)),
        .order_id = detail::readBigEndian(body.subspan(16, 8)),
        .reason = static_cast<std::uint16_t>(detail::readBigEndian(body.subspan(24, 2))),
    };
}

constexpr std::array<std::uint8_t, detail::fill_frame_size> encodeFill(
    std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint64_t order_id,
    std::uint64_t trade_id, std::uint64_t price_ticks, std::uint32_t quantity,
    std::uint32_t remaining) noexcept {
    std::array<std::uint8_t, detail::fill_frame_size> frame{};
    const auto header = encodeHeader(detail::fill_frame_size, detail::fill_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, command_sequence, 8);
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    next_field = detail::writeBigEndian(next_field, trade_id, 8);
    next_field = detail::writeBigEndian(next_field, price_ticks, 8);
    next_field = detail::writeBigEndian(next_field, quantity, 4);
    detail::writeBigEndian(next_field, remaining, 4);
    return frame;
}

constexpr std::optional<FillFields> decodeFill(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::fill_frame_size, detail::fill_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return FillFields{
        .command_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .event_sequence = detail::readBigEndian(body.subspan(8, 8)),
        .order_id = detail::readBigEndian(body.subspan(16, 8)),
        .trade_id = detail::readBigEndian(body.subspan(24, 8)),
        .price_ticks = detail::readBigEndian(body.subspan(32, 8)),
        .quantity = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(40, 4))),
        .remaining = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(44, 4))),
    };
}

constexpr std::array<std::uint8_t, detail::cancelled_frame_size> encodeCancelled(
    std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint64_t order_id,
    std::uint32_t cancelled_quantity, std::uint16_t reason) noexcept {
    std::array<std::uint8_t, detail::cancelled_frame_size> frame{};
    const auto header = encodeHeader(detail::cancelled_frame_size, detail::cancelled_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, command_sequence, 8);
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    next_field = detail::writeBigEndian(next_field, cancelled_quantity, 4);
    detail::writeBigEndian(next_field, reason, 2);
    return frame;
}

constexpr std::optional<CancelledFields> decodeCancelled(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::cancelled_frame_size, detail::cancelled_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return CancelledFields{
        .command_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .event_sequence = detail::readBigEndian(body.subspan(8, 8)),
        .order_id = detail::readBigEndian(body.subspan(16, 8)),
        .cancelled_quantity = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(24, 4))),
        .reason = static_cast<std::uint16_t>(detail::readBigEndian(body.subspan(28, 2))),
    };
}

constexpr std::array<std::uint8_t, detail::rested_frame_size> encodeRested(
    std::uint64_t command_sequence, std::uint64_t event_sequence, std::uint64_t order_id,
    std::uint32_t remaining) noexcept {
    std::array<std::uint8_t, detail::rested_frame_size> frame{};
    const auto header = encodeHeader(detail::rested_frame_size, detail::rested_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, command_sequence, 8);
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    next_field = detail::writeBigEndian(next_field, order_id, 8);
    detail::writeBigEndian(next_field, remaining, 4);
    return frame;
}

constexpr std::optional<RestedFields> decodeRested(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::rested_frame_size, detail::rested_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return RestedFields{
        .command_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .event_sequence = detail::readBigEndian(body.subspan(8, 8)),
        .order_id = detail::readBigEndian(body.subspan(16, 8)),
        .remaining = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(24, 4))),
    };
}

constexpr std::array<std::uint8_t, detail::level_frame_size> encodeLevel(
    std::uint64_t event_sequence, std::uint8_t wire_side, std::uint64_t price_ticks,
    std::uint64_t aggregate_quantity) noexcept {
    std::array<std::uint8_t, detail::level_frame_size> frame{};
    const auto header = encodeHeader(detail::level_frame_size, detail::level_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    *next_field = wire_side;
    ++next_field;
    next_field = detail::writeBigEndian(next_field, price_ticks, 8);
    detail::writeBigEndian(next_field, aggregate_quantity, 8);
    return frame;
}

constexpr std::optional<LevelFields> decodeLevel(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::level_frame_size, detail::level_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return LevelFields{
        .event_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .wire_side = body[8],
        .price_ticks = detail::readBigEndian(body.subspan(9, 8)),
        .aggregate_quantity = detail::readBigEndian(body.subspan(17, 8)),
    };
}

constexpr std::array<std::uint8_t, detail::trade_frame_size> encodeTrade(
    std::uint64_t event_sequence, std::uint64_t price_ticks, std::uint32_t quantity) noexcept {
    std::array<std::uint8_t, detail::trade_frame_size> frame{};
    const auto header = encodeHeader(detail::trade_frame_size, detail::trade_type);

    auto* next_field = std::copy(header.begin(), header.end(), frame.data());
    next_field = detail::writeBigEndian(next_field, event_sequence, 8);
    next_field = detail::writeBigEndian(next_field, price_ticks, 8);
    detail::writeBigEndian(next_field, quantity, 4);
    return frame;
}

constexpr std::optional<TradeFields> decodeTrade(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::trade_frame_size, detail::trade_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return TradeFields{
        .event_sequence = detail::readBigEndian(body.subspan(0, 8)),
        .price_ticks = detail::readBigEndian(body.subspan(8, 8)),
        .quantity = static_cast<std::uint32_t>(detail::readBigEndian(body.subspan(16, 4))),
    };
}

constexpr std::array<std::uint8_t, detail::snapshot_marker_frame_size> encodeSnapBegin(
    std::uint64_t watermark) noexcept {
    return detail::encodeSnapshotMarker(detail::snap_begin_type, watermark);
}

constexpr std::optional<std::uint64_t> decodeSnapBegin(std::span<const std::uint8_t> bytes) noexcept {
    return detail::decodeSnapshotMarker(bytes, detail::snap_begin_type);
}

constexpr std::array<std::uint8_t, detail::snap_level_frame_size> encodeSnapLevel(
    std::uint8_t wire_side, std::uint64_t price_ticks, std::uint64_t aggregate_quantity) noexcept {
    std::array<std::uint8_t, detail::snap_level_frame_size> frame{};
    const auto header = encodeHeader(detail::snap_level_frame_size, detail::snap_level_type);

    auto* body = std::copy(header.begin(), header.end(), frame.data());
    *body = wire_side;
    auto* quantity_field = detail::writeBigEndian(body + 1, price_ticks, 8);
    detail::writeBigEndian(quantity_field, aggregate_quantity, 8);
    return frame;
}

constexpr std::optional<SnapLevelFields> decodeSnapLevel(std::span<const std::uint8_t> bytes) noexcept {
    if (!detail::isExactFrame(bytes, detail::snap_level_frame_size, detail::snap_level_type)) {
        return std::nullopt;
    }

    const auto body = bytes.subspan(detail::header_size);
    return SnapLevelFields{
        .wire_side = body[0],
        .price_ticks = detail::readBigEndian(body.subspan(1, 8)),
        .aggregate_quantity = detail::readBigEndian(body.subspan(9, 8)),
    };
}

constexpr std::array<std::uint8_t, detail::snapshot_marker_frame_size> encodeSnapEnd(
    std::uint64_t watermark) noexcept {
    return detail::encodeSnapshotMarker(detail::snap_end_type, watermark);
}

constexpr std::optional<std::uint64_t> decodeSnapEnd(std::span<const std::uint8_t> bytes) noexcept {
    return detail::decodeSnapshotMarker(bytes, detail::snap_end_type);
}

} // namespace rialto::net
