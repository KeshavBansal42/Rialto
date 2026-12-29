#include "interactive_client.hpp"
#include "price_format.hpp"

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "rialto/net/socket_io.hpp"

namespace rialto {
namespace {

using namespace net;

constexpr std::string_view prompt = "rialto> ";

void printHelp() {
    std::cout << "buy <price> <quantity>     Place a limit buy\n"
                 "sell <price> <quantity>    Place a limit sell\n"
                 "market buy <quantity>     Place a market buy\n"
                 "market sell <quantity>    Place a market sell\n"
                 "cancel <order_id>          Cancel a resting order on this connection\n"
                 "subscribe                  Request a snapshot and start streaming market data\n"
                 "help                       Show commands\n"
                 "quit                       Close the connection\n";
}

template <typename UInt>
bool readPositive(std::istream& input, UInt& number) {
    std::string token;
    if (!(input >> token)) {
        return false;
    }
    const auto* end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, number);
    return parsed.ec == std::errc{} && parsed.ptr == end && number > 0;
}

bool hasExtraArguments(std::istream& input) {
    std::string extra;
    return static_cast<bool>(input >> extra);
}

enum class InputResult { Continue, Quit, Failed };

InputResult sendOrder(int fd, std::uint64_t& next_order_id, std::uint8_t side, Quantity quantity,
                      std::optional<std::uint64_t> price) {
    if (next_order_id == 0) {
        std::cerr << "No order IDs left on this connection.\n";
        return InputResult::Continue;
    }

    const auto order_id = next_order_id;
    const bool sent = price ? sendAll(fd, encodeNewLimit(order_id, side, *price, quantity))
                            : sendAll(fd, encodeNewMarket(order_id, side, quantity));
    if (!sent) {
        return InputResult::Failed;
    }
    ++next_order_id;
    std::cout << "Sent order " << order_id << '\n';
    return InputResult::Continue;
}

InputResult handleCommand(int fd, std::uint64_t& next_order_id, const std::string& line) {
    std::istringstream input(line);
    std::string action;
    if (!(input >> action)) {
        return InputResult::Continue;
    }

    if (action == "buy" || action == "sell" || action == "market") {
        const bool market = action == "market";
        std::string side = action;
        if (market) {
            input >> side;
        }

        std::uint64_t price = 0;
        Quantity quantity = 0;
        if ((side != "buy" && side != "sell") ||
            (!market && (!readPositive(input, price) || !std::in_range<Price>(price))) ||
            !readPositive(input, quantity) || hasExtraArguments(input)) {
            std::cerr << (market ? "Use market buy <quantity> or market sell <quantity>.\n"
                                 : "Use buy <price> <quantity> or sell <price> <quantity>.\n");
            return InputResult::Continue;
        }

        const std::uint8_t wire_side = side == "buy" ? 0 : 1;
        return sendOrder(fd, next_order_id, wire_side, quantity, market ? std::nullopt : std::optional{price});
    }

    if (action == "cancel") {
        OrderId order_id = 0;
        if (!readPositive(input, order_id) || hasExtraArguments(input)) {
            std::cerr << "Use cancel <order_id>.\n";
            return InputResult::Continue;
        }
        return sendAll(fd, encodeCancel(order_id)) ? InputResult::Continue : InputResult::Failed;
    }

    if (hasExtraArguments(input)) {
        std::cerr << "Unexpected arguments. Type help for commands.\n";
    } else if (action == "subscribe") {
        return sendAll(fd, encodeSubscribe()) ? InputResult::Continue : InputResult::Failed;
    } else if (action == "quit") {
        return InputResult::Quit;
    } else if (action == "help") {
        printHelp();
    } else {
        std::cerr << "Unknown command. Type help for commands.\n";
    }
    return InputResult::Continue;
}

class CommandInput {
public:
    InputResult read(int socket_fd, bool show_prompt) {
        std::array<char, 256> bytes;
        const auto count = ::read(STDIN_FILENO, bytes.data(), bytes.size());
        if (count < 0) {
            if (errno == EINTR) {
                return InputResult::Continue;
            }
            std::perror("read stdin");
            return InputResult::Failed;
        }
        if (count == 0) {
            if (!discard_line_ && handleCommand(socket_fd, next_order_id_, line_) == InputResult::Failed) {
                return InputResult::Failed;
            }
            return InputResult::Quit;
        }

        for (const char character : std::string_view(bytes.data(), static_cast<std::size_t>(count))) {
            if (character == '\n') {
                if (!discard_line_) {
                    const auto result = handleCommand(socket_fd, next_order_id_, line_);
                    if (result != InputResult::Continue) {
                        return result;
                    }
                }
                line_.clear();
                discard_line_ = false;
                if (show_prompt) {
                    std::cout << prompt;
                }
            } else if (!discard_line_) {
                if (line_.size() == max_command_length) {
                    std::cerr << "Command is too long.\n";
                    discard_line_ = true;
                } else {
                    line_.push_back(character);
                }
            }
        }
        return InputResult::Continue;
    }

private:
    static constexpr std::size_t max_command_length = 256;
    std::string line_;
    std::uint64_t next_order_id_ = 1;
    bool discard_line_ = false;
};

template <typename Fields>
void printOrderEvent(std::string_view name, const Fields& fields) {
    std::cout << name << " order_id=" << fields.order_id << " command_sequence=" << fields.command_sequence
              << " event_sequence=" << fields.event_sequence;
}

std::string_view bookSide(std::uint8_t side) {
    switch (side) {
        case 0: return "bid";
        case 1: return "ask";
        default: return "unknown";
    }
}

std::string_view reasonDescription(std::uint16_t reason) {
    switch (reason) {
        case 1: return "invalid order";
        case 2: return "stale or duplicate order ID";
        case 3: return "order missing or owned by another connection";
        case 4: return "capacity reached";
        case 5: return "unfilled market quantity";
        case 6: return "user cancel";
        default: return "unknown reason";
    }
}

std::string displayPrice(std::uint64_t ticks, std::optional<std::uint32_t> tick_size_cents) {
    if (tick_size_cents && std::in_range<Price>(ticks)) {
        if (auto dollars = formatPriceDollars(static_cast<Price>(ticks), *tick_size_cents)) {
            return std::move(*dollars);
        }
    }
    return std::to_string(ticks);
}

bool printFrame(std::span<const std::uint8_t> frame, std::optional<std::uint32_t> tick_size_cents) {
    if (const auto accepted = decodeAccepted(frame)) {
        printOrderEvent("ACCEPTED", *accepted);
    } else if (const auto rejected = decodeRejected(frame)) {
        printOrderEvent("REJECTED", *rejected);
        std::cout << " reason=" << rejected->reason << " (" << reasonDescription(rejected->reason) << ')';
    } else if (const auto fill = decodeFill(frame)) {
        printOrderEvent("FILL", *fill);
        std::cout << " trade_id=" << fill->trade_id << " price=" << displayPrice(fill->price_ticks, tick_size_cents)
                  << " quantity=" << fill->quantity << " remaining=" << fill->remaining;
    } else if (const auto cancelled = decodeCancelled(frame)) {
        printOrderEvent("CANCELLED", *cancelled);
        std::cout << " cancelled_quantity=" << cancelled->cancelled_quantity << " reason=" << cancelled->reason
                  << " (" << reasonDescription(cancelled->reason) << ')';
    } else if (const auto rested = decodeRested(frame)) {
        printOrderEvent("RESTED", *rested);
        std::cout << " remaining=" << rested->remaining;
    } else if (const auto begin = decodeSnapBegin(frame)) {
        std::cout << "SNAP_BEGIN watermark=" << *begin;
    } else if (const auto snapshot_level = decodeSnapLevel(frame)) {
        std::cout << "SNAP_LEVEL side=" << bookSide(snapshot_level->wire_side)
                  << " price=" << displayPrice(snapshot_level->price_ticks, tick_size_cents)
                  << " quantity=" << snapshot_level->aggregate_quantity;
    } else if (const auto end = decodeSnapEnd(frame)) {
        std::cout << "SNAP_END watermark=" << *end;
    } else if (const auto level = decodeLevel(frame)) {
        std::cout << "LEVEL event_sequence=" << level->event_sequence << " side=" << bookSide(level->wire_side)
                  << " price=" << displayPrice(level->price_ticks, tick_size_cents)
                  << " quantity=" << level->aggregate_quantity;
    } else if (const auto trade = decodeTrade(frame)) {
        std::cout << "TRADE event_sequence=" << trade->event_sequence
                  << " price=" << displayPrice(trade->price_ticks, tick_size_cents)
                  << " quantity=" << trade->quantity;
    } else {
        return false;
    }
    std::cout << '\n';
    return true;
}

bool printPendingFrames(ReceiveBuffer& buffer, bool show_prompt, std::optional<std::uint32_t> tick_size_cents) {
    bool printed = false;
    for (auto frame = peekFrame(buffer.bytes()); frame.status != FrameStatus::NeedMore;
         frame = peekFrame(buffer.bytes())) {
        if (!printed && show_prompt) {
            std::cout << '\n';
        }
        if (frame.status == FrameStatus::InvalidHeader ||
            !printFrame(buffer.bytes().first(frame.frame_size), tick_size_cents)) {
            std::cerr << "Invalid or unsupported frame from the server.\n";
            return false;
        }
        buffer.consume(frame.frame_size);
        printed = true;
    }
    if (printed && show_prompt) {
        std::cout << prompt;
    }
    std::cout << std::flush;
    return true;
}

} // namespace

int runInteractiveClient(int socket_fd, net::ReceiveBuffer& buffer, std::optional<std::uint32_t> tick_size_cents) {
    using Clock = std::chrono::steady_clock;
    const bool show_prompt = ::isatty(STDIN_FILENO) && ::isatty(STDOUT_FILENO);
    std::cout << "Type help for commands.\n";
    if (show_prompt) {
        std::cout << prompt;
    }
    if (!printPendingFrames(buffer, show_prompt, tick_size_cents)) {
        return 1;
    }

    std::array<pollfd, 2> watched{{{socket_fd, POLLIN, 0}, {STDIN_FILENO, POLLIN, 0}}};
    CommandInput commands;
    std::optional<Clock::time_point> close_deadline;
    std::array<std::uint8_t, net::detail::max_frame_size> incoming;
    for (;;) {
        int timeout_ms = -1;
        if (close_deadline) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(*close_deadline - Clock::now());
            if (remaining.count() <= 0) {
                std::cerr << "Timed out waiting for final server replies.\n";
                return 1;
            }
            timeout_ms = static_cast<int>(remaining.count());
        }

        const int ready = ::poll(watched.data(), watched.size(), timeout_ms);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            std::perror("poll");
            return 1;
        }

        if (watched[0].revents != 0) {
            const auto count = ::recv(socket_fd, incoming.data(), incoming.size(), 0);
            if (count < 0) {
                if (errno == EINTR) {
                    continue;
                }
                std::perror("recv");
                return 1;
            }
            if (count == 0) {
                if (!buffer.bytes().empty()) {
                    std::cerr << "Server closed during a frame.\n";
                    return 1;
                }
                if (!close_deadline) {
                    std::cout << (show_prompt ? "\n" : "")
                              << "Server disconnected. Reconnect and subscribe for a fresh snapshot.\n";
                }
                return 0;
            }
            if (!buffer.append(std::span{incoming}.first(static_cast<std::size_t>(count)))) {
                std::cerr << "Receive buffer is full.\n";
                return 1;
            }
            if (!printPendingFrames(buffer, show_prompt && !close_deadline, tick_size_cents)) {
                return 1;
            }
        }

        if (watched[1].revents != 0) {
            const auto result = commands.read(socket_fd, show_prompt);
            std::cout << std::flush;
            if (result == InputResult::Failed) {
                return 1;
            }
            if (result == InputResult::Quit) {
                // Tell the gateway there are no more commands and keep reading the replies in flight.
                if (::shutdown(socket_fd, SHUT_WR) == -1) {
                    std::perror("shutdown");
                    return 1;
                }
                watched[1].fd = -1;
                close_deadline = Clock::now() + std::chrono::seconds{5};
            }
        }
    }
}

} // namespace rialto
