#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <limits>
#include <span>
#include <variant>

#include "rialto/net/codec.hpp"

namespace {

using rialto::net::AcceptedFields;
using rialto::net::CancelFields;
using rialto::net::CancelledFields;
using rialto::net::decodeAccepted;
using rialto::net::decodeCancel;
using rialto::net::decodeCancelled;
using rialto::net::decodeFill;
using rialto::net::decodeHeader;
using rialto::net::decodeHello;
using rialto::net::decodeLevel;
using rialto::net::decodeNewLimit;
using rialto::net::decodeNewMarket;
using rialto::net::decodeRejected;
using rialto::net::decodeRequest;
using rialto::net::decodeRested;
using rialto::net::decodeSnapBegin;
using rialto::net::decodeSnapEnd;
using rialto::net::decodeSnapLevel;
using rialto::net::decodeSubscribe;
using rialto::net::decodeTrade;
using rialto::net::encodeAccepted;
using rialto::net::encodeCancel;
using rialto::net::encodeCancelled;
using rialto::net::encodeFill;
using rialto::net::encodeHeader;
using rialto::net::encodeHello;
using rialto::net::encodeLevel;
using rialto::net::encodeNewLimit;
using rialto::net::encodeNewMarket;
using rialto::net::encodeRejected;
using rialto::net::encodeRested;
using rialto::net::encodeSnapBegin;
using rialto::net::encodeSnapEnd;
using rialto::net::encodeSnapLevel;
using rialto::net::encodeSubscribe;
using rialto::net::encodeTrade;
using rialto::net::FillFields;
using rialto::net::NewLimitFields;
using rialto::net::NewMarketFields;
using rialto::net::RejectedFields;
using rialto::net::RestedFields;

using HeaderBytes = std::array<std::uint8_t, 4>;
using NewLimitBytes = std::array<std::uint8_t, 25>;

constexpr HeaderBytes new_limit_header{0x00, 0x19, 0x01, 0x01};
constexpr NewLimitBytes golden_buy{
    0x00, 0x19, 0x01, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
    0x00, 0x00, 0x00, 0x0A,
};
constexpr NewLimitBytes golden_sell{
    0x00, 0x19, 0x01, 0x01,
    0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
    0x01,
    0x10, 0x20, 0x30, 0x40, 0x50, 0x60, 0x70, 0x80,
    0x89, 0xAB, 0xCD, 0xEF,
};
constexpr std::array<std::uint8_t, 17> golden_market_sell{
    0x00, 0x11, 0x01, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x01,
    0x00, 0x00, 0x00, 0x0A,
};
constexpr std::array<std::uint8_t, 12> golden_cancel{
    0x00, 0x0C, 0x01, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
};
constexpr HeaderBytes golden_subscribe{0x00, 0x04, 0x01, 0x04};
constexpr std::array<std::uint8_t, 12> golden_hello{
    0x00, 0x0C, 0x01, 0x80,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
};
constexpr std::array<std::uint8_t, 28> golden_accepted{
    0x00, 0x1C, 0x01, 0x81,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
};
constexpr std::array<std::uint8_t, 30> golden_rejected{
    0x00, 0x1E, 0x01, 0x82,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x01,
};
constexpr std::array<std::uint8_t, 52> golden_fill{
    0x00, 0x34, 0x01, 0x83,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x05,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
    0x00, 0x00, 0x00, 0x06,
    0x00, 0x00, 0x00, 0x07,
};
constexpr std::array<std::uint8_t, 34> golden_cancelled{
    0x00, 0x22, 0x01, 0x84,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x0A,
    0x00, 0x06,
};
constexpr std::array<std::uint8_t, 32> golden_rested{
    0x00, 0x20, 0x01, 0x85,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
    0x00, 0x00, 0x00, 0x07,
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
    }
    return condition;
}

bool decodesTo(std::span<const std::uint8_t> bytes, const NewLimitFields& expected) {
    const auto fields = decodeNewLimit(bytes);
    return fields && fields->order_id == expected.order_id && fields->wire_side == expected.wire_side &&
           fields->price_ticks == expected.price_ticks && fields->quantity == expected.quantity;
}

bool testValidHeaders() {
    struct HeaderCase {
        HeaderBytes bytes;
        std::uint16_t length;
        std::uint8_t type;
    };
    constexpr std::array cases{
        HeaderCase{{0x00, 0x04, 0x01, 0x04}, 4, 0x04},
        HeaderCase{new_limit_header, 25, 0x01},
        HeaderCase{{0x01, 0x00, 0x01, 0x01}, 256, 0x01},
    };
    for (const auto& test : cases) {
        const auto header = decodeHeader(test.bytes);
        if (encodeHeader(test.length, test.type) != test.bytes || !header ||
            header->total_length != test.length || header->version != 1 || header->type != test.type) {
            std::cerr << "Header for length " << test.length << " did not match the wire format.\n";
            return false;
        }
    }
    const auto header = decodeHeader(golden_buy);
    return expect(header && header->total_length == 25 && header->version == 1 && header->type == 0x01,
                  "Expected to decode the header at the start of a complete frame.");
}

bool testMalformedHeaders() {
    const std::span<const std::uint8_t> bytes{new_limit_header};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeHeader(bytes.first(size))) {
            std::cerr << "Accepted a header with only " << size << " bytes.\n";
            return false;
        }
    }
    return expect(!decodeHeader(HeaderBytes{0x00, 0x00, 0x01, 0x01}), "Accepted a zero frame length.") &&
           expect(!decodeHeader(HeaderBytes{0x00, 0x03, 0x01, 0x01}), "Accepted a frame length below 4.") &&
           expect(!decodeHeader(HeaderBytes{0x01, 0x01, 0x01, 0x01}), "Accepted a frame length above 256.") &&
           expect(!decodeHeader(HeaderBytes{0x00, 0x19, 0x02, 0x01}), "Accepted protocol version 2.");
}

bool testNewLimitGoldenFrames() {
    constexpr NewLimitFields buy{1, 0, 100, 10};
    constexpr NewLimitFields sell{0x0123456789ABCDEFULL, 1, 0x1020304050607080ULL, 0x89ABCDEFU};
    return expect(encodeNewLimit(buy.order_id, buy.wire_side, buy.price_ticks, buy.quantity) == golden_buy,
                  "Encoded buy differs from the protocol example.") &&
           expect(decodesTo(golden_buy, buy), "Decoded buy differs from the protocol example.") &&
           expect(encodeNewLimit(sell.order_id, sell.wire_side, sell.price_ticks, sell.quantity) == golden_sell,
                  "Encoded sell differs from the expected byte order or field layout.") &&
           expect(decodesTo(golden_sell, sell), "Decoded sell differs from the expected fields.");
}

bool testNewLimitMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_buy};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeNewLimit(bytes.first(size))) {
            std::cerr << "Accepted a NEW_LIMIT prefix of " << size << " bytes.\n";
            return false;
        }
    }

    std::array<std::uint8_t, golden_buy.size() + 1> with_trailing_byte{};
    std::copy(golden_buy.begin(), golden_buy.end(), with_trailing_byte.begin());

    auto bad_header = golden_buy;
    bad_header[3] = 0x03;
    const bool wrong_type_rejected = expect(!decodeNewLimit(bad_header), "Accepted a CANCEL type as NEW_LIMIT.");
    bad_header = golden_buy;
    bad_header[2] = 0x02;
    const bool wrong_version_rejected = expect(!decodeNewLimit(bad_header), "Accepted a NEW_LIMIT with version 2.");
    bad_header = golden_buy;
    bad_header[1] = 24;
    const bool short_length_rejected = expect(!decodeNewLimit(bad_header), "Accepted a declared length of 24.");
    bad_header[1] = 26;
    const bool long_length_rejected = expect(!decodeNewLimit(bad_header), "Accepted a declared length of 26.");
    const bool trailing_byte_rejected = expect(!decodeNewLimit(with_trailing_byte),
                                               "Accepted an extra byte after a NEW_LIMIT frame.");

    return wrong_type_rejected && wrong_version_rejected && short_length_rejected &&
           long_length_rejected && trailing_byte_rejected;
}

bool testNewLimitWireFieldRoundTrips() {
    constexpr auto max_u64 = std::numeric_limits<std::uint64_t>::max();
    constexpr auto max_u32 = std::numeric_limits<std::uint32_t>::max();
    constexpr std::array cases{
        NewLimitFields{max_u64, 1, 0x7FFFFFFFFFFFFFFFULL, max_u32},
        NewLimitFields{0, 0, 0, 0},
        NewLimitFields{42, 0xFF, max_u64, 1},
    };
    for (const auto& fields : cases) {
        const auto bytes = encodeNewLimit(fields.order_id, fields.wire_side, fields.price_ticks, fields.quantity);
        if (!expect(decodesTo(bytes, fields), "NEW_LIMIT round trip changed a raw wire field.")) {
            return false;
        }
    }
    return true;
}

bool testNewMarketGoldenFrame() {
    const auto decoded = decodeNewMarket(golden_market_sell);
    return expect(encodeNewMarket(1, 1, 10) == golden_market_sell,
                  "Encoded NEW_MARKET sell differs from the expected bytes.") &&
           expect(decoded && decoded->order_id == 1 && decoded->wire_side == 1 && decoded->quantity == 10,
                  "Decoded NEW_MARKET sell differs from the expected fields.");
}

bool testNewMarketMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_market_sell};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeNewMarket(bytes.first(size))) {
            std::cerr << "Accepted a NEW_MARKET prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_market_sell;
    wrong_type[3] = 0x01;
    auto wrong_length = golden_market_sell;
    wrong_length[1] = 18;
    auto wrong_version = golden_market_sell;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_market_sell.size() + 1> with_trailing_byte{};
    std::copy(golden_market_sell.begin(), golden_market_sell.end(), with_trailing_byte.begin());

    return expect(!decodeNewMarket(wrong_type), "Accepted a NEW_LIMIT type as NEW_MARKET.") &&
           expect(!decodeNewMarket(wrong_length), "Accepted a NEW_MARKET with a declared length of 18.") &&
           expect(!decodeNewMarket(wrong_version), "Accepted a NEW_MARKET with version 2.") &&
           expect(!decodeNewMarket(with_trailing_byte), "Accepted an extra byte after a NEW_MARKET frame.");
}

bool testCancelGoldenFrame() {
    const auto order_id = decodeCancel(golden_cancel);
    constexpr std::uint64_t wide_order_id = 0xFEDCBA9876543210ULL;
    const auto round_trip = decodeCancel(encodeCancel(wide_order_id));

    return expect(encodeCancel(1) == golden_cancel, "Encoded CANCEL differs from the expected bytes.") &&
           expect(order_id && *order_id == 1, "Decoded CANCEL differs from the expected order ID.") &&
           expect(round_trip && *round_trip == wide_order_id, "CANCEL round trip changed a 64-bit order ID.");
}

bool testCancelMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_cancel};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeCancel(bytes.first(size))) {
            std::cerr << "Accepted a CANCEL prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_length = golden_cancel;
    wrong_length[1] = 13;
    auto wrong_version = golden_cancel;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_cancel.size() + 1> with_trailing_byte{};
    std::copy(golden_cancel.begin(), golden_cancel.end(), with_trailing_byte.begin());

    return expect(!decodeCancel(golden_hello), "Accepted a same-length HELLO as CANCEL.") &&
           expect(!decodeCancel(wrong_length), "Accepted a CANCEL with a declared length of 13.") &&
           expect(!decodeCancel(wrong_version), "Accepted a CANCEL with version 2.") &&
           expect(!decodeCancel(with_trailing_byte), "Accepted an extra byte after a CANCEL frame.");
}

bool testSubscribeGoldenFrame() {
    return expect(encodeSubscribe() == golden_subscribe, "Encoded SUBSCRIBE differs from the expected bytes.") &&
           expect(decodeSubscribe(golden_subscribe), "Expected to decode the four-byte SUBSCRIBE frame.");
}

bool testSubscribeMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_subscribe};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeSubscribe(bytes.first(size))) {
            std::cerr << "Accepted a SUBSCRIBE prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_version = golden_subscribe;
    wrong_version[2] = 2;
    auto wrong_type = golden_subscribe;
    wrong_type[3] = 0x03;
    auto wrong_length = golden_subscribe;
    wrong_length[1] = 5;
    std::array<std::uint8_t, golden_subscribe.size() + 1> with_trailing_byte{};
    std::copy(golden_subscribe.begin(), golden_subscribe.end(), with_trailing_byte.begin());

    return expect(!decodeSubscribe(with_trailing_byte), "Accepted an extra byte after a SUBSCRIBE frame.") &&
           expect(!decodeSubscribe(wrong_version), "Accepted a SUBSCRIBE with version 2.") &&
           expect(!decodeSubscribe(wrong_type), "Accepted a CANCEL type as SUBSCRIBE.") &&
           expect(!decodeSubscribe(wrong_length), "Accepted a SUBSCRIBE with a declared length of 5.");
}

bool testDecodeRequest() {
    const auto limit = decodeRequest(golden_buy);
    const auto market = decodeRequest(golden_market_sell);
    const auto cancel = decodeRequest(golden_cancel);
    const auto subscribe = decodeRequest(golden_subscribe);
    if (!limit || !market || !cancel || !subscribe) {
        std::cerr << "Expected all four client requests to decode.\n";
        return false;
    }

    const auto* limit_fields = std::get_if<NewLimitFields>(&*limit);
    const auto* market_fields = std::get_if<NewMarketFields>(&*market);
    const auto* cancel_fields = std::get_if<CancelFields>(&*cancel);

    return expect(limit_fields && limit_fields->order_id == 1 && limit_fields->wire_side == 0 &&
                      limit_fields->price_ticks == 100 && limit_fields->quantity == 10,
                  "Expected NEW_LIMIT with the original order fields.") &&
           expect(market_fields && market_fields->order_id == 1 && market_fields->wire_side == 1 &&
                      market_fields->quantity == 10,
                  "Expected NEW_MARKET with the original order fields.") &&
           expect(cancel_fields && cancel_fields->order_id == 1, "Expected CANCEL with order ID 1.") &&
           expect(std::holds_alternative<rialto::net::SubscribeFields>(*subscribe), "Expected SUBSCRIBE.");
}

bool testDecodeRequestRejectsInvalidFrames() {
    const std::span<const std::uint8_t> market{golden_market_sell};
    auto wrong_length = golden_cancel;
    wrong_length[1] = 13;
    auto wrong_version = golden_buy;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_buy.size() + 1> with_trailing_byte{};
    std::copy(golden_buy.begin(), golden_buy.end(), with_trailing_byte.begin());

    return expect(!decodeRequest(golden_hello), "Accepted HELLO as a client request.") &&
           expect(!decodeRequest(golden_accepted), "Accepted ACCEPTED as a client request.") &&
           expect(!decodeRequest(HeaderBytes{0x00, 0x04, 0x01, 0xFF}), "Accepted an unknown request type.") &&
           expect(!decodeRequest(market.first(3)), "Accepted a request with an incomplete header.") &&
           expect(!decodeRequest(market.first(market.size() - 1)), "Accepted a truncated NEW_MARKET request.") &&
           expect(!decodeRequest(wrong_length), "Accepted a CANCEL with an incorrect declared length.") &&
           expect(!decodeRequest(wrong_version), "Accepted a NEW_LIMIT with version 2.") &&
           expect(!decodeRequest(with_trailing_byte), "Accepted an extra byte after a NEW_LIMIT request.");
}

bool testHelloGoldenFrame() {
    const auto client_id = decodeHello(golden_hello);
    constexpr std::uint64_t wide_client_id = 0xFEDCBA9876543210ULL;
    const auto round_trip = decodeHello(encodeHello(wide_client_id));

    return expect(encodeHello(1) == golden_hello, "Encoded HELLO differs from the expected bytes.") &&
           expect(client_id && *client_id == 1, "Decoded HELLO differs from the expected client ID.") &&
           expect(round_trip && *round_trip == wide_client_id, "HELLO round trip changed a 64-bit client ID.");
}

bool testHelloMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_hello};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeHello(bytes.first(size))) {
            std::cerr << "Accepted a HELLO prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_length = golden_hello;
    wrong_length[1] = 13;
    auto wrong_version = golden_hello;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_hello.size() + 1> with_trailing_byte{};
    std::copy(golden_hello.begin(), golden_hello.end(), with_trailing_byte.begin());

    return expect(!decodeHello(golden_cancel), "Accepted a same-length CANCEL as HELLO.") &&
           expect(!decodeHello(wrong_length), "Accepted a HELLO with a declared length of 13.") &&
           expect(!decodeHello(wrong_version), "Accepted a HELLO with version 2.") &&
           expect(!decodeHello(with_trailing_byte), "Accepted an extra byte after a HELLO frame.");
}

bool testAcceptedGoldenFrame() {
    const auto decoded = decodeAccepted(golden_accepted);
    constexpr AcceptedFields wide{0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL, 0x89ABCDEF01234567ULL};
    const auto round_trip = decodeAccepted(encodeAccepted(wide.command_sequence, wide.event_sequence, wide.order_id));

    return expect(encodeAccepted(2, 3, 4) == golden_accepted,
                  "Encoded ACCEPTED differs from the expected bytes.") &&
           expect(decoded && decoded->command_sequence == 2 && decoded->event_sequence == 3 &&
                      decoded->order_id == 4,
                  "Decoded ACCEPTED differs from the expected fields.") &&
           expect(round_trip && round_trip->command_sequence == wide.command_sequence &&
                      round_trip->event_sequence == wide.event_sequence && round_trip->order_id == wide.order_id,
                  "ACCEPTED round trip changed a 64-bit field.");
}

bool testAcceptedMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_accepted};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeAccepted(bytes.first(size))) {
            std::cerr << "Accepted an ACCEPTED prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_accepted;
    wrong_type[3] = 0x82;
    auto wrong_length = golden_accepted;
    wrong_length[1] = 29;
    auto wrong_version = golden_accepted;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_accepted.size() + 1> with_trailing_byte{};
    std::copy(golden_accepted.begin(), golden_accepted.end(), with_trailing_byte.begin());

    return expect(!decodeAccepted(wrong_type), "Accepted a REJECTED type as ACCEPTED.") &&
           expect(!decodeAccepted(wrong_length), "Accepted an ACCEPTED with a declared length of 29.") &&
           expect(!decodeAccepted(wrong_version), "Accepted an ACCEPTED with version 2.") &&
           expect(!decodeAccepted(with_trailing_byte), "Accepted an extra byte after an ACCEPTED frame.");
}

bool testRejectedGoldenFrame() {
    const auto decoded = decodeRejected(golden_rejected);
    constexpr RejectedFields wide{0x0123456789ABCDEFULL, 0xFEDCBA9876543210ULL, 0x89ABCDEF01234567ULL, 0xABCD};
    const auto round_trip = decodeRejected(
        encodeRejected(wide.command_sequence, wide.event_sequence, wide.order_id, wide.reason));

    return expect(encodeRejected(2, 3, 4, 1) == golden_rejected,
                  "Encoded REJECTED differs from the expected bytes.") &&
           expect(decoded && decoded->command_sequence == 2 && decoded->event_sequence == 3 &&
                      decoded->order_id == 4 && decoded->reason == 1,
                  "Decoded REJECTED differs from the expected fields.") &&
           expect(round_trip && round_trip->command_sequence == wide.command_sequence &&
                      round_trip->event_sequence == wide.event_sequence && round_trip->order_id == wide.order_id &&
                      round_trip->reason == wide.reason,
                  "REJECTED round trip changed a raw field.");
}

bool testRejectedMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_rejected};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeRejected(bytes.first(size))) {
            std::cerr << "Accepted a REJECTED prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_rejected;
    wrong_type[3] = 0x81;
    auto wrong_length = golden_rejected;
    wrong_length[1] = 31;
    auto wrong_version = golden_rejected;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_rejected.size() + 1> with_trailing_byte{};
    std::copy(golden_rejected.begin(), golden_rejected.end(), with_trailing_byte.begin());

    return expect(!decodeRejected(wrong_type), "Accepted an ACCEPTED type as REJECTED.") &&
           expect(!decodeRejected(wrong_length), "Accepted a REJECTED with a declared length of 31.") &&
           expect(!decodeRejected(wrong_version), "Accepted a REJECTED with version 2.") &&
           expect(!decodeRejected(with_trailing_byte), "Accepted an extra byte after a REJECTED frame.");
}

bool testFillGoldenFrame() {
    const auto decoded = decodeFill(golden_fill);
    constexpr FillFields wide{
        .command_sequence = 0x0123456789ABCDEFULL,
        .event_sequence = 0xFEDCBA9876543210ULL,
        .order_id = 0x89ABCDEF01234567ULL,
        .trade_id = 0x1020304050607080ULL,
        .price_ticks = 0x7FFFFFFFFFFFFFFFULL,
        .quantity = 0xFEDCBA98U,
        .remaining = 0x89ABCDEFU,
    };
    const auto round_trip = decodeFill(encodeFill(wide.command_sequence, wide.event_sequence,
                                                 wide.order_id, wide.trade_id, wide.price_ticks,
                                                 wide.quantity, wide.remaining));

    return expect(encodeFill(2, 3, 4, 5, 100, 6, 7) == golden_fill,
                  "Encoded FILL differs from the expected bytes.") &&
           expect(decoded && decoded->command_sequence == 2 && decoded->event_sequence == 3 &&
                      decoded->order_id == 4 && decoded->trade_id == 5 && decoded->price_ticks == 100 &&
                      decoded->quantity == 6 && decoded->remaining == 7,
                  "Decoded FILL differs from the expected fields.") &&
           expect(round_trip && round_trip->command_sequence == wide.command_sequence &&
                      round_trip->event_sequence == wide.event_sequence && round_trip->order_id == wide.order_id &&
                      round_trip->trade_id == wide.trade_id && round_trip->price_ticks == wide.price_ticks &&
                      round_trip->quantity == wide.quantity && round_trip->remaining == wide.remaining,
                  "FILL round trip changed a raw field.");
}

bool testFillMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_fill};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeFill(bytes.first(size))) {
            std::cerr << "Accepted a FILL prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_fill;
    wrong_type[3] = 0x82;
    auto wrong_length = golden_fill;
    wrong_length[1] = 53;
    auto wrong_version = golden_fill;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_fill.size() + 1> with_trailing_byte{};
    std::copy(golden_fill.begin(), golden_fill.end(), with_trailing_byte.begin());

    return expect(!decodeFill(wrong_type), "Accepted a REJECTED type as FILL.") &&
           expect(!decodeFill(wrong_length), "Accepted a FILL with a declared length of 53.") &&
           expect(!decodeFill(wrong_version), "Accepted a FILL with version 2.") &&
           expect(!decodeFill(with_trailing_byte), "Accepted an extra byte after a FILL frame.");
}

bool testCancelledGoldenFrame() {
    const auto decoded = decodeCancelled(golden_cancelled);
    constexpr CancelledFields wide{
        .command_sequence = 0x0123456789ABCDEFULL,
        .event_sequence = 0xFEDCBA9876543210ULL,
        .order_id = 0x89ABCDEF01234567ULL,
        .cancelled_quantity = 0xFEDCBA98U,
        .reason = 0xABCD,
    };
    const auto round_trip = decodeCancelled(encodeCancelled(
        wide.command_sequence, wide.event_sequence, wide.order_id, wide.cancelled_quantity, wide.reason));

    return expect(encodeCancelled(2, 3, 4, 10, 6) == golden_cancelled,
                  "Encoded CANCELLED differs from the expected bytes.") &&
           expect(decoded && decoded->command_sequence == 2 && decoded->event_sequence == 3 &&
                      decoded->order_id == 4 && decoded->cancelled_quantity == 10 && decoded->reason == 6,
                  "Decoded CANCELLED differs from the expected fields.") &&
           expect(round_trip && round_trip->command_sequence == wide.command_sequence &&
                      round_trip->event_sequence == wide.event_sequence && round_trip->order_id == wide.order_id &&
                      round_trip->cancelled_quantity == wide.cancelled_quantity && round_trip->reason == wide.reason,
                  "CANCELLED round trip changed a raw field.");
}

bool testCancelledMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_cancelled};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeCancelled(bytes.first(size))) {
            std::cerr << "Accepted a CANCELLED prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_cancelled;
    wrong_type[3] = 0x03;
    auto wrong_length = golden_cancelled;
    wrong_length[1] = 35;
    auto wrong_version = golden_cancelled;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_cancelled.size() + 1> with_trailing_byte{};
    std::copy(golden_cancelled.begin(), golden_cancelled.end(), with_trailing_byte.begin());

    return expect(!decodeCancelled(wrong_type), "Accepted a CANCEL type as CANCELLED.") &&
           expect(!decodeCancelled(wrong_length), "Accepted a CANCELLED with a declared length of 35.") &&
           expect(!decodeCancelled(wrong_version), "Accepted a CANCELLED with version 2.") &&
           expect(!decodeCancelled(with_trailing_byte), "Accepted an extra byte after a CANCELLED frame.");
}

bool testRestedGoldenFrame() {
    const auto decoded = decodeRested(golden_rested);
    constexpr RestedFields wide{
        .command_sequence = 0x0123456789ABCDEFULL,
        .event_sequence = 0xFEDCBA9876543210ULL,
        .order_id = 0x89ABCDEF01234567ULL,
        .remaining = 0xFEDCBA98U,
    };
    const auto round_trip = decodeRested(
        encodeRested(wide.command_sequence, wide.event_sequence, wide.order_id, wide.remaining));

    return expect(encodeRested(2, 3, 4, 7) == golden_rested, "Encoded RESTED differs from the expected bytes.") &&
           expect(decoded && decoded->command_sequence == 2 && decoded->event_sequence == 3 &&
                      decoded->order_id == 4 && decoded->remaining == 7,
                  "Decoded RESTED differs from the expected fields.") &&
           expect(round_trip && round_trip->command_sequence == wide.command_sequence &&
                      round_trip->event_sequence == wide.event_sequence && round_trip->order_id == wide.order_id &&
                      round_trip->remaining == wide.remaining,
                  "RESTED round trip changed a raw field.");
}

bool testRestedMalformedFrames() {
    const std::span<const std::uint8_t> bytes{golden_rested};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeRested(bytes.first(size))) {
            std::cerr << "Accepted a RESTED prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = golden_rested;
    wrong_type[3] = 0x84;
    auto wrong_length = golden_rested;
    wrong_length[1] = 33;
    auto wrong_version = golden_rested;
    wrong_version[2] = 2;
    std::array<std::uint8_t, golden_rested.size() + 1> with_trailing_byte{};
    std::copy(golden_rested.begin(), golden_rested.end(), with_trailing_byte.begin());

    return expect(!decodeRested(wrong_type), "Accepted a CANCELLED type as RESTED.") &&
           expect(!decodeRested(wrong_length), "Accepted a RESTED with a declared length of 33.") &&
           expect(!decodeRested(wrong_version), "Accepted a RESTED with version 2.") &&
           expect(!decodeRested(with_trailing_byte), "Accepted an extra byte after a RESTED frame.");
}

bool testLevelRoundTrip() {
    constexpr std::uint64_t event_sequence = 0x0102030405060708ULL;
    constexpr std::array<std::uint8_t, 29> expected{
        0x00, 0x1D, 0x01, 0x90,
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06,
    };

    const auto encoded = encodeLevel(event_sequence, 0, 100, 6);
    const auto decoded = decodeLevel(encoded);
    constexpr std::uint64_t wide_quantity = 4'294'967'296ULL;
    const auto wide = decodeLevel(encodeLevel(event_sequence, 0, 100, wide_quantity));
    return expect(encoded == expected, "Encoded LEVEL differs from the expected bytes.") &&
           expect(decoded && decoded->event_sequence == event_sequence && decoded->wire_side == 0 &&
                      decoded->price_ticks == 100 && decoded->aggregate_quantity == 6,
                  "Expected a LEVEL bid update for 6 units at 100 with the original event sequence.") &&
           expect(wide && wide->aggregate_quantity == wide_quantity,
                  "Expected LEVEL to preserve the full 64-bit aggregate quantity.");
}

bool testLevelRemovalRoundTrip() {
    const auto decoded = decodeLevel(encodeLevel(9, 0, 100, 0));
    return expect(decoded && decoded->event_sequence == 9 && decoded->wire_side == 0 &&
                      decoded->price_ticks == 100 && decoded->aggregate_quantity == 0,
                  "Expected LEVEL to preserve the zero quantity that removes the bid at 100.");
}

bool testTradeRoundTrip() {
    constexpr std::uint64_t event_sequence = 0x0123456789ABCDEFULL;
    constexpr std::array<std::uint8_t, 24> expected{
        0x00, 0x18, 0x01, 0x91,
        0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
        0x00, 0x00, 0x00, 0x04,
    };

    const auto encoded = encodeTrade(event_sequence, 100, 4);
    const auto decoded = decodeTrade(encoded);
    return expect(encoded == expected, "Encoded TRADE differs from the expected bytes.") &&
           expect(decoded && decoded->event_sequence == event_sequence && decoded->price_ticks == 100 &&
                      decoded->quantity == 4,
                  "Expected a TRADE for 4 units at 100 with the original event sequence.");
}

bool testTradeRejectsTruncatedFrames() {
    const auto encoded = encodeTrade(42, 100, 4);
    const std::span<const std::uint8_t> bytes{encoded};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeTrade(bytes.first(size))) {
            std::cerr << "Accepted a TRADE prefix of " << size << " bytes.\n";
            return false;
        }
    }
    return true;
}

bool testSnapshotMarkerRoundTrips() {
    constexpr std::uint64_t watermark = 0xFEDCBA9876543210ULL;
    constexpr std::array<std::uint8_t, 12> expected_begin{
        0x00, 0x0C, 0x01, 0x92,
        0xFE, 0xDC, 0xBA, 0x98, 0x76, 0x54, 0x32, 0x10,
    };
    auto expected_end = expected_begin;
    expected_end[3] = 0x94;

    const auto begin = encodeSnapBegin(watermark);
    const auto end = encodeSnapEnd(watermark);
    return expect(begin == expected_begin, "Encoded SNAP_BEGIN differs from the expected bytes.") &&
           expect(end == expected_end, "Encoded SNAP_END differs from the expected bytes.") &&
           expect(decodeSnapBegin(begin) == watermark, "SNAP_BEGIN round trip changed the 64-bit watermark.") &&
           expect(decodeSnapEnd(end) == watermark, "SNAP_END round trip changed the 64-bit watermark.");
}

bool testSnapshotMarkerTypes() {
    return expect(!decodeSnapBegin(encodeSnapEnd(42)), "Accepted a SNAP_END frame as SNAP_BEGIN.") &&
           expect(!decodeSnapEnd(encodeSnapBegin(42)), "Accepted a SNAP_BEGIN frame as SNAP_END.");
}

bool testSnapLevelRoundTrip() {
    constexpr std::uint64_t aggregate_quantity = 4'294'967'296ULL;
    constexpr std::array<std::uint8_t, 21> expected{
        0x00, 0x15, 0x01, 0x93,
        0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
        0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
    };

    const auto encoded = encodeSnapLevel(0, 100, aggregate_quantity);
    const auto decoded = decodeSnapLevel(encoded);
    return expect(encoded == expected, "Encoded SNAP_LEVEL differs from the expected bytes.") &&
           expect(decoded && decoded->wire_side == 0 && decoded->price_ticks == 100 &&
                      decoded->aggregate_quantity == aggregate_quantity,
                  "Expected a SNAP_LEVEL bid at 100 with a 64-bit aggregate quantity of 4,294,967,296.");
}

bool testSnapLevelRejectsMalformedFrames() {
    const auto encoded = encodeSnapLevel(0, 100, 4'294'967'296ULL);
    const std::span<const std::uint8_t> bytes{encoded};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeSnapLevel(bytes.first(size))) {
            std::cerr << "Accepted a SNAP_LEVEL prefix of " << size << " bytes.\n";
            return false;
        }
    }

    auto wrong_type = encoded;
    wrong_type[3] = 0x92;
    return expect(!decodeSnapLevel(wrong_type), "Accepted a frame with SNAP_BEGIN type as SNAP_LEVEL.");
}

} // namespace

int main() {
    const bool valid_headers_passed = testValidHeaders();
    const bool malformed_headers_passed = testMalformedHeaders();
    const bool golden_frames_passed = testNewLimitGoldenFrames();
    const bool malformed_frames_passed = testNewLimitMalformedFrames();
    const bool round_trips_passed = testNewLimitWireFieldRoundTrips();
    const bool market_golden_frame_passed = testNewMarketGoldenFrame();
    const bool market_malformed_frames_passed = testNewMarketMalformedFrames();
    const bool cancel_golden_frame_passed = testCancelGoldenFrame();
    const bool cancel_malformed_frames_passed = testCancelMalformedFrames();
    const bool subscribe_golden_frame_passed = testSubscribeGoldenFrame();
    const bool subscribe_malformed_frames_passed = testSubscribeMalformedFrames();
    const bool request_decode_passed = testDecodeRequest();
    const bool invalid_requests_rejected = testDecodeRequestRejectsInvalidFrames();
    const bool hello_golden_frame_passed = testHelloGoldenFrame();
    const bool hello_malformed_frames_passed = testHelloMalformedFrames();
    const bool accepted_golden_frame_passed = testAcceptedGoldenFrame();
    const bool accepted_malformed_frames_passed = testAcceptedMalformedFrames();
    const bool rejected_golden_frame_passed = testRejectedGoldenFrame();
    const bool rejected_malformed_frames_passed = testRejectedMalformedFrames();
    const bool fill_golden_frame_passed = testFillGoldenFrame();
    const bool fill_malformed_frames_passed = testFillMalformedFrames();
    const bool cancelled_golden_frame_passed = testCancelledGoldenFrame();
    const bool cancelled_malformed_frames_passed = testCancelledMalformedFrames();
    const bool rested_golden_frame_passed = testRestedGoldenFrame();
    const bool rested_malformed_frames_passed = testRestedMalformedFrames();
    const bool level_round_trip_passed = testLevelRoundTrip();
    const bool level_removal_round_trip_passed = testLevelRemovalRoundTrip();
    const bool trade_round_trip_passed = testTradeRoundTrip();
    const bool trade_truncated_frames_rejected = testTradeRejectsTruncatedFrames();
    const bool snapshot_marker_round_trips_passed = testSnapshotMarkerRoundTrips();
    const bool snapshot_marker_types_passed = testSnapshotMarkerTypes();
    const bool snapshot_level_round_trip_passed = testSnapLevelRoundTrip();
    const bool snapshot_level_malformed_frames_passed = testSnapLevelRejectsMalformedFrames();
    if (!valid_headers_passed || !malformed_headers_passed || !golden_frames_passed ||
        !malformed_frames_passed || !round_trips_passed || !market_golden_frame_passed ||
        !market_malformed_frames_passed || !cancel_golden_frame_passed || !cancel_malformed_frames_passed ||
        !subscribe_golden_frame_passed || !subscribe_malformed_frames_passed ||
        !request_decode_passed || !invalid_requests_rejected ||
        !hello_golden_frame_passed || !hello_malformed_frames_passed ||
        !accepted_golden_frame_passed || !accepted_malformed_frames_passed ||
        !rejected_golden_frame_passed || !rejected_malformed_frames_passed ||
        !fill_golden_frame_passed || !fill_malformed_frames_passed ||
        !cancelled_golden_frame_passed || !cancelled_malformed_frames_passed ||
        !rested_golden_frame_passed || !rested_malformed_frames_passed ||
        !level_round_trip_passed || !level_removal_round_trip_passed ||
        !trade_round_trip_passed || !trade_truncated_frames_rejected ||
        !snapshot_marker_round_trips_passed || !snapshot_marker_types_passed ||
        !snapshot_level_round_trip_passed || !snapshot_level_malformed_frames_passed) {
        return 1;
    }
    return 0;
}
