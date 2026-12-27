#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>
#include <variant>

#include "rialto/journal/codec.hpp"

namespace {

using rialto::journal::decodeCommandRecord;
using rialto::journal::encodeCommandRecord;

constexpr std::array<std::uint8_t, 43> golden_record{
    0x00, 0x2B,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x2A,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x19, 0x01, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07,
    0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x64,
    0x00, 0x00, 0x00, 0x0A,
};

bool testRoundTrip() {
    const rialto::EngineCommand command{
        .client_id = 2,
        .command_sequence = 42,
        .payload = rialto::NewLimitFields{.order_id = 7, .wire_side = 0, .price_ticks = 100, .quantity = 10},
    };
    const auto encoded = encodeCommandRecord(command);
    if (!encoded || *encoded != golden_record) {
        std::cerr << "Expected the NEW_LIMIT journal record to match the wire layout.\n";
        return false;
    }

    const auto decoded = decodeCommandRecord(*encoded);
    if (!decoded || decoded->command_sequence != 42 || decoded->client_id != 2) {
        std::cerr << "Expected the journal record to preserve command 42 and client 2.\n";
        return false;
    }
    const auto* order = std::get_if<rialto::NewLimitFields>(&decoded->payload);
    if (!order || order->order_id != 7 || order->wire_side != 0 || order->price_ticks != 100 || order->quantity != 10) {
        std::cerr << "Expected the journal record to preserve order 7 buying 10 at 100.\n";
        return false;
    }
    return true;
}

bool testRejectsTruncatedRecord() {
    const std::span<const std::uint8_t> bytes{golden_record};
    for (std::size_t size = 0; size < bytes.size(); ++size) {
        if (decodeCommandRecord(bytes.first(size))) {
            std::cerr << "Decoded a truncated journal record of " << size << " bytes.\n";
            return false;
        }
    }
    return true;
}

bool testRejectsInvalidLength() {
    auto bytes = golden_record;
    bytes[1] = 0x2A;
    if (decodeCommandRecord(bytes)) {
        std::cerr << "Expected the decoder to reject an incorrect journal record length.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool round_trip_passed = testRoundTrip();
    const bool truncated_record_rejected = testRejectsTruncatedRecord();
    const bool invalid_length_rejected = testRejectsInvalidLength();
    return round_trip_passed && truncated_record_rejected && invalid_length_rejected ? 0 : 1;
}
