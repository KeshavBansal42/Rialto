#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <span>

#include "rialto/net/codec.hpp"
#include "rialto/net/framing.hpp"

namespace {

using rialto::net::encodeCancel;
using rialto::net::encodeNewLimit;
using rialto::net::FrameStatus;
using rialto::net::peekFrame;
using rialto::net::ReceiveBuffer;

bool testIncompleteFrame() {
    constexpr auto frame = encodeNewLimit(1, 0, 100, 10);
    const std::span<const std::uint8_t> bytes{frame};
    for (std::size_t size = 0; size < frame.size(); ++size) {
        const auto result = peekFrame(bytes.first(size));
        if (result.status != FrameStatus::NeedMore || result.frame_size != 0) {
            std::cerr << "Expected NeedMore after " << size << " bytes of NEW_LIMIT.\n";
            return false;
        }
    }

    const auto result = peekFrame(bytes);
    if (result.status != FrameStatus::Ready || result.frame_size != 25) {
        std::cerr << "Expected a complete 25-byte NEW_LIMIT frame.\n";
        return false;
    }
    return true;
}

bool testInvalidHeaders() {
    using HeaderBytes = std::array<std::uint8_t, 4>;
    constexpr std::array invalid_headers{
        HeaderBytes{0x00, 0x03, 0x01, 0x01},
        HeaderBytes{0x01, 0x01, 0x01, 0x01},
        HeaderBytes{0x00, 0x19, 0x02, 0x01},
    };

    for (const auto& header : invalid_headers) {
        const auto result = peekFrame(header);
        if (result.status != FrameStatus::InvalidHeader || result.frame_size != 0) {
            std::cerr << "Expected InvalidHeader for an out-of-range length or unsupported version.\n";
            return false;
        }
    }
    return true;
}

bool testConsecutiveFrames() {
    constexpr auto first = encodeNewLimit(1, 0, 100, 10);
    constexpr auto second = encodeCancel(1);
    std::array<std::uint8_t, first.size() + second.size()> buffer{};
    const auto second_start = std::copy(first.begin(), first.end(), buffer.begin());
    std::copy(second.begin(), second.end(), second_start);

    const std::span<const std::uint8_t> bytes{buffer};
    const auto first_result = peekFrame(bytes);
    if (first_result.status != FrameStatus::Ready || first_result.frame_size != first.size()) {
        std::cerr << "Expected the first frame's size with two complete frames in the buffer.\n";
        return false;
    }

    const auto second_result = peekFrame(bytes.subspan(first_result.frame_size));
    if (second_result.status != FrameStatus::Ready || second_result.frame_size != second.size()) {
        std::cerr << "Expected the second frame after skipping the first.\n";
        return false;
    }

    const auto with_partial_second = peekFrame(bytes.first(first.size() + 3));
    if (with_partial_second.status != FrameStatus::Ready || with_partial_second.frame_size != first.size()) {
        std::cerr << "Expected the first frame to be ready with a partial second header.\n";
        return false;
    }
    return true;
}

bool testReceiveBufferRetainsPartialFrame() {
    constexpr auto cancel = encodeCancel(1);
    constexpr auto limit = encodeNewLimit(2, 0, 100, 10);
    const std::span<const std::uint8_t> limit_bytes{limit};
    constexpr std::size_t partial_size = 3;
    std::array<std::uint8_t, cancel.size() + partial_size> first_read{};
    const auto limit_start = std::copy(cancel.begin(), cancel.end(), first_read.begin());
    std::copy_n(limit.begin(), partial_size, limit_start);

    ReceiveBuffer buffer;
    if (!buffer.append(first_read)) {
        std::cerr << "Expected the first read to fit in the receive buffer.\n";
        return false;
    }
    const auto first = peekFrame(buffer.bytes());
    if (first.status != FrameStatus::Ready || first.frame_size != cancel.size() ||
        !std::ranges::equal(buffer.bytes().first(first.frame_size), cancel)) {
        std::cerr << "Expected a complete CANCEL at the start of the buffer.\n";
        return false;
    }
    if (!buffer.consume(first.frame_size) ||
        !std::ranges::equal(buffer.bytes(), limit_bytes.first(partial_size)) ||
        peekFrame(buffer.bytes()).status != FrameStatus::NeedMore) {
        std::cerr << "Expected the three NEW_LIMIT bytes to survive consuming the CANCEL.\n";
        return false;
    }

    if (!buffer.append(limit_bytes.subspan(partial_size))) {
        std::cerr << "Expected the rest of NEW_LIMIT to fit in the receive buffer.\n";
        return false;
    }
    const auto second = peekFrame(buffer.bytes());
    if (second.status != FrameStatus::Ready || second.frame_size != limit.size() ||
        !std::ranges::equal(buffer.bytes(), limit) || !buffer.consume(second.frame_size) ||
        !buffer.bytes().empty()) {
        std::cerr << "Expected a complete NEW_LIMIT and an empty buffer after consuming it.\n";
        return false;
    }
    return true;
}

bool testReceiveBufferBounds() {
    ReceiveBuffer buffer;
    if (!buffer.append({}) || !buffer.consume(0) || buffer.consume(1) || !buffer.bytes().empty()) {
        std::cerr << "Receive buffer did not handle empty input or consumption correctly.\n";
        return false;
    }

    std::array<std::uint8_t, 1024> payload{};
    for (std::size_t index = 0; index < payload.size(); ++index) {
        payload[index] = static_cast<std::uint8_t>(index);
    }
    const std::span<const std::uint8_t> payload_bytes{payload};
    const auto almost_full = payload_bytes.first(payload.size() - 1);
    if (!buffer.append(almost_full) || buffer.append(payload_bytes.last(2)) ||
        !std::ranges::equal(buffer.bytes(), almost_full)) {
        std::cerr << "Expected an oversized append to preserve the stored bytes.\n";
        return false;
    }
    if (!buffer.append(payload_bytes.last(1)) || buffer.append(payload_bytes.last(1)) ||
        buffer.consume(payload.size() + 1) || !std::ranges::equal(buffer.bytes(), payload)) {
        std::cerr << "Receive buffer did not enforce capacity and consumption bounds.\n";
        return false;
    }
    if (!buffer.consume(1) || !std::ranges::equal(buffer.bytes(), payload_bytes.subspan(1))) {
        std::cerr << "Expected the overlapping shift to preserve the remaining payload.\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    const bool incomplete_frame_passed = testIncompleteFrame();
    const bool invalid_headers_passed = testInvalidHeaders();
    const bool consecutive_frames_passed = testConsecutiveFrames();
    const bool receive_buffer_frames_passed = testReceiveBufferRetainsPartialFrame();
    const bool receive_buffer_bounds_passed = testReceiveBufferBounds();
    if (!incomplete_frame_passed || !invalid_headers_passed || !consecutive_frames_passed ||
        !receive_buffer_frames_passed || !receive_buffer_bounds_passed) {
        return 1;
    }
    return 0;
}
