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

} // namespace

int main() {
    const bool incomplete_frame_passed = testIncompleteFrame();
    const bool invalid_headers_passed = testInvalidHeaders();
    const bool consecutive_frames_passed = testConsecutiveFrames();
    if (!incomplete_frame_passed || !invalid_headers_passed || !consecutive_frames_passed) {
        return 1;
    }
    return 0;
}
