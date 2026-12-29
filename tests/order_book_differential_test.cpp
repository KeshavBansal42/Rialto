#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <unordered_map>
#include <variant>
#include <vector>

#include "rialto/book.hpp"
#include "rialto/types.hpp"

namespace rialto {

struct OrderBookTestAccess {
    static std::size_t orderIndexBucketCount(const OrderBook& book) {
        return book.order_index_.bucket_count();
    }

    static bool matchesRestingOrders(const OrderBook& book,
                                    const std::vector<LimitOrder>& expected) {
        if (book.order_index_.size() != expected.size()) {
            return false;
        }

        std::size_t index = 0;
        const auto matches_levels = [&](const auto& levels, Side side) {
            for (const auto& [price, level] : levels) {
                if (level.empty()) {
                    return false;
                }

                std::uint64_t total = 0;
                const auto matches_order = [&](const LimitOrder& order) {
                    if (index == expected.size()) {
                        return false;
                    }
                    const auto& expected_order = expected[index++];
                    if (order.key != expected_order.key || order.side != side ||
                        order.side != expected_order.side || order.price != price ||
                        order.price != expected_order.price || order.quantity == 0 ||
                        order.quantity != expected_order.quantity) {
                        return false;
                    }
                    const auto location = book.order_index_.find(order.key);
                    if (location == book.order_index_.end() || location->second.side != side ||
                        location->second.price != price || &book.orderAt(location->second.handle) != &order) {
                        return false;
                    }
                    total += order.quantity;
                    return true;
                };

                if (const auto* fifo = std::get_if<OrderPool::Fifo>(&level.orders)) {
                    auto previous = OrderPool::no_slot;
                    for (auto slot = fifo->head; slot != OrderPool::no_slot;) {
                        const auto* order = book.order_pool_->get(slot);
                        if (!order || !matches_order(*order)) {
                            return false;
                        }
                        const auto& links = book.order_pool_->slots_[slot];
                        if (links.previous != previous) {
                            return false;
                        }
                        previous = slot;
                        slot = links.next;
                    }
                    if (fifo->tail != previous) {
                        return false;
                    }
                } else {
                    for (const auto& order : std::get<OrderBook::OrderList>(level.orders)) {
                        if (!matches_order(order)) {
                            return false;
                        }
                    }
                }

                if (total != level.total_quantity) {
                    return false;
                }
            }
            return true;
        };

        return matches_levels(book.bids_, Side::Buy) && matches_levels(book.asks_, Side::Sell) &&
               index == expected.size();
    }
};

} // namespace rialto

namespace {

std::optional<std::size_t> findBestCrossingOrder(
    const std::vector<rialto::LimitOrder>& resting_orders, rialto::Side incoming_side,
    std::optional<rialto::Price> limit) {
    std::optional<std::size_t> best_index;
    const bool buying = incoming_side == rialto::Side::Buy;

    for (std::size_t index = 0; index < resting_orders.size(); ++index) {
        const rialto::LimitOrder& order = resting_orders[index];
        if (order.side == incoming_side ||
            (limit.has_value() && (buying ? order.price > *limit : order.price < *limit))) {
            continue;
        }

        if (!best_index.has_value()) {
            best_index = index;
            continue;
        }

        // A strictly better price wins. Equal prices retain arrival order.
        const rialto::Price best_price = resting_orders[*best_index].price;
        if (buying ? order.price < best_price : order.price > best_price) {
            best_index = index;
        }
    }

    return best_index;
}

std::optional<rialto::Trade> referenceMatchOnce(
    std::vector<rialto::LimitOrder>& resting_orders, const rialto::OrderKey& key,
    rialto::Side side, std::optional<rialto::Price> limit, rialto::Quantity& remaining) {
    if (remaining == 0) {
        return std::nullopt;
    }

    const auto best_index = findBestCrossingOrder(resting_orders, side, limit);
    if (!best_index.has_value()) {
        return std::nullopt;
    }

    const auto resting = resting_orders.begin() + static_cast<std::ptrdiff_t>(*best_index);
    const rialto::Quantity fill_quantity = std::min(remaining, resting->quantity);
    const rialto::Quantity incoming_after_fill = remaining - fill_quantity;
    const rialto::Quantity resting_after_fill = resting->quantity - fill_quantity;
    const bool buying = side == rialto::Side::Buy;
    const rialto::Trade trade{
        .buy_key = buying ? key : resting->key,
        .sell_key = buying ? resting->key : key,
        .quantity = fill_quantity,
        .price = resting->price,
        .buy_remaining = buying ? incoming_after_fill : resting_after_fill,
        .sell_remaining = buying ? resting_after_fill : incoming_after_fill,
    };

    remaining = incoming_after_fill;
    resting->quantity = resting_after_fill;
    if (resting->quantity == 0) {
        resting_orders.erase(resting);
    }

    return trade;
}

class ReferenceBook {
public:
    std::optional<std::vector<rialto::Trade>> submit(const rialto::OrderKey& key,
                                                  rialto::Side side,
                                                  std::optional<rialto::Price> limit,
                                                  rialto::Quantity& remaining) {
        if (remaining == 0 || (limit.has_value() && *limit <= 0) ||
            (side != rialto::Side::Buy && side != rialto::Side::Sell)) {
            return std::nullopt;
        }
        const auto accepted = last_accepted_ids_.find(key.client_id);
        if (accepted != last_accepted_ids_.end() && key.order_id <= accepted->second) {
            return std::nullopt;
        }

        std::vector<rialto::Trade> trades;
        while (auto trade = referenceMatchOnce(resting_orders_, key, side, limit, remaining)) {
            trades.push_back(*trade);
        }
        if (limit.has_value() && remaining > 0) {
            resting_orders_.push_back({key, side, *limit, remaining});
        }
        last_accepted_ids_[key.client_id] = key.order_id;
        return trades;
    }

    bool cancel(const rialto::OrderKey& key) {
        const auto order = std::find_if(resting_orders_.begin(), resting_orders_.end(),
                                        [&](const auto& resting) { return resting.key == key; });
        if (order == resting_orders_.end()) {
            return false;
        }
        resting_orders_.erase(order);
        return true;
    }

    const std::vector<rialto::LimitOrder>& restingOrders() const {
        return resting_orders_;
    }

    std::vector<rialto::LimitOrder> canonicalOrders() const {
        auto orders = resting_orders_;
        std::stable_sort(orders.begin(), orders.end(), [](const auto& left, const auto& right) {
            if (left.side != right.side) {
                return left.side == rialto::Side::Buy;
            }
            if (left.side == rialto::Side::Buy) {
                return left.price > right.price;
            }
            return left.price < right.price;
        });
        return orders;
    }

private:
    std::vector<rialto::LimitOrder> resting_orders_;
    std::unordered_map<rialto::ClientId, rialto::OrderId> last_accepted_ids_;
};

bool sameTrade(const rialto::Trade& left, const rialto::Trade& right) {
    return left.buy_key == right.buy_key && left.sell_key == right.sell_key &&
           left.quantity == right.quantity && left.price == right.price &&
           left.buy_remaining == right.buy_remaining && left.sell_remaining == right.sell_remaining;
}

bool sameResult(const std::optional<std::vector<rialto::Trade>>& actual,
                const std::optional<std::vector<rialto::Trade>>& expected) {
    if (actual.has_value() != expected.has_value()) {
        return false;
    }
    if (!expected.has_value()) {
        return true;
    }
    return std::equal(actual->begin(), actual->end(), expected->begin(), expected->end(), sameTrade);
}

bool testBuyFillAgainstReference() {
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder incoming_buy{{3, 7}, rialto::Side::Buy, 103, 5};
    std::vector<rialto::LimitOrder> resting_orders{first_sell, second_sell};
    rialto::LimitOrder reference_buy = incoming_buy;

    const auto reference_trade = referenceMatchOnce(
        resting_orders, reference_buy.key, reference_buy.side, reference_buy.price,
        reference_buy.quantity);
    if (!reference_trade.has_value() || reference_trade->buy_key != incoming_buy.key ||
        reference_trade->sell_key != first_sell.key || reference_trade->quantity != 3 ||
        reference_trade->price != 101) {
        std::cerr << "Expected the reference buy to fill 3 units at 101 with the first seller.\n";
        return false;
    }
    if (reference_buy.quantity != 2) {
        std::cerr << "Expected 2 units left on the reference buy.\n";
        return false;
    }
    if (resting_orders.size() != 1 || resting_orders.front().key != second_sell.key ||
        resting_orders.front().quantity != 4) {
        std::cerr << "Expected only the second seller's 4 units to remain in the reference book.\n";
        return false;
    }

    rialto::OrderBook book;
    if (!book.addOrder(first_sell) || !book.addOrder(second_sell)) {
        std::cerr << "Could not add the resting sells for the buy fill comparison.\n";
        return false;
    }

    rialto::LimitOrder book_buy = incoming_buy;
    const auto book_trade = book.matchBuyOnce(book_buy);
    if (!book_trade.has_value() || !sameTrade(*book_trade, *reference_trade)) {
        std::cerr << "Rialto disagreed with the reference buy fill.\n";
        return false;
    }

    const rialto::LimitOrder& remaining_sell = resting_orders.front();
    if (book_buy.quantity != reference_buy.quantity ||
        book.askQuantityAt(remaining_sell.price) != remaining_sell.quantity) {
        std::cerr << "Rialto disagreed with the reference quantities after one fill.\n";
        return false;
    }
    if (book.hasOrder(first_sell.key) || !book.hasOrder(remaining_sell.key)) {
        std::cerr << "Rialto disagreed with the reference resting sells after one fill.\n";
        return false;
    }

    std::cout << "Buy fill comparison passed.\n";
    return true;
}

bool testCrossingAskAgainstReference() {
    const std::vector<rialto::LimitOrder> resting_orders{
        {{3, 7}, rialto::Side::Sell, 105, 4},
        {{2, 7}, rialto::Side::Sell, 101, 3},
        {{1, 7}, rialto::Side::Sell, 101, 4},
    };

    struct Scenario {
        rialto::Price buy_limit;
        std::optional<std::size_t> expected_index;
    };
    const Scenario scenarios[]{{100, std::nullopt}, {103, 1}};

    for (const Scenario& scenario : scenarios) {
        const auto best_index = findBestCrossingOrder(
            resting_orders, rialto::Side::Buy, scenario.buy_limit);
        if (best_index != scenario.expected_index) {
            std::cerr << "Unexpected reference ask for buy limit " << scenario.buy_limit << ".\n";
            return false;
        }

        rialto::OrderBook book;
        for (const rialto::LimitOrder& order : resting_orders) {
            if (!book.addOrder(order)) {
                std::cerr << "Could not add the resting sells for the reference comparison.\n";
                return false;
            }
        }

        rialto::LimitOrder buy{{4, 7}, rialto::Side::Buy, scenario.buy_limit, 1};
        const auto trades = book.matchLimitOrder(buy);
        const std::size_t expected_trade_count = best_index.has_value() ? 1 : 0;
        if (!trades.has_value() || trades->size() != expected_trade_count) {
            std::cerr << "Rialto disagreed with the reference trade count for buy limit "
                      << scenario.buy_limit << ".\n";
            return false;
        }

        if (best_index.has_value()) {
            const rialto::LimitOrder& expected_sell = resting_orders[*best_index];
            const rialto::Trade& trade = trades->front();
            if (trade.sell_key != expected_sell.key || trade.price != expected_sell.price ||
                trade.quantity != 1) {
                std::cerr << "Rialto disagreed with the reference fill for buy limit "
                          << scenario.buy_limit << ".\n";
                return false;
            }
        }
    }

    std::cout << "Crossing ask reference test passed.\n";
    return true;
}

bool testLimitBuySweepAgainstReference() {
    const rialto::LimitOrder first_sell{{1, 7}, rialto::Side::Sell, 101, 3};
    const rialto::LimitOrder second_sell{{2, 7}, rialto::Side::Sell, 101, 4};
    const rialto::LimitOrder higher_sell{{3, 7}, rialto::Side::Sell, 105, 6};
    const rialto::LimitOrder incoming_buy{{4, 7}, rialto::Side::Buy, 103, 8};
    ReferenceBook reference;
    rialto::OrderBook book;

    for (const auto& sell : {first_sell, second_sell, higher_sell}) {
        rialto::Quantity reference_remaining = sell.quantity;
        rialto::LimitOrder book_sell = sell;
        if (!reference.submit(sell.key, sell.side, sell.price, reference_remaining).has_value() ||
            !book.matchLimitOrder(book_sell).has_value()) {
            std::cerr << "Could not set up the limit buy sweep.\n";
            return false;
        }
    }

    rialto::Quantity reference_remaining = incoming_buy.quantity;
    rialto::LimitOrder book_buy = incoming_buy;
    const auto expected = reference.submit(
        incoming_buy.key, incoming_buy.side, incoming_buy.price, reference_remaining);
    const auto actual = book.matchLimitOrder(book_buy);

    if (!expected.has_value() || expected->size() != 2 ||
        (*expected)[0].sell_key != first_sell.key || (*expected)[0].price != 101 ||
        (*expected)[0].quantity != 3 || (*expected)[1].sell_key != second_sell.key ||
        (*expected)[1].price != 101 || (*expected)[1].quantity != 4 || reference_remaining != 1 ||
        !sameResult(actual, expected) || book_buy.quantity != reference_remaining) {
        std::cerr << "Expected two FIFO fills at 101 and 1 unit left on the buy.\n";
        return false;
    }

    const auto expected_orders = reference.canonicalOrders();
    if (expected_orders.size() != 2 || expected_orders[0].key != incoming_buy.key ||
        expected_orders[0].price != 103 || expected_orders[0].quantity != 1 ||
        expected_orders[1].key != higher_sell.key || expected_orders[1].price != 105 ||
        expected_orders[1].quantity != 6 ||
        !rialto::OrderBookTestAccess::matchesRestingOrders(book, expected_orders)) {
        std::cerr << "Expected 1 unit resting at 103 and 6 units still offered at 105.\n";
        return false;
    }

    std::cout << "Limit buy sweep comparison passed.\n";
    return true;
}

enum class CommandType { Limit, Market, Cancel };

struct Command {
    CommandType type;
    rialto::OrderKey key;
    rialto::Side side = rialto::Side::Buy;
    rialto::Price price = 0;
    rialto::Quantity quantity = 0;
};

using ClientSequences = std::array<rialto::OrderId, 8>;

Command generateCommand(std::mt19937& random, ClientSequences& client_sequences,
                        const std::vector<rialto::LimitOrder>& resting_orders) {
    const auto roll = random() % 100;
    if (roll >= 85) {
        if (roll < 96 && !resting_orders.empty()) {
            const auto index = random() % resting_orders.size();
            return {CommandType::Cancel, resting_orders[index].key};
        }
        return {CommandType::Cancel, {0, random()}};
    }

    const auto client_index = random() % client_sequences.size();
    const auto next_id = ++client_sequences[client_index];
    const auto variant = random() % 16;
    const auto order_id = variant == 0 && next_id > 1 ? 1 + random() % (next_id - 1) : next_id;
    const auto side = random() % 2 == 0 ? rialto::Side::Buy : rialto::Side::Sell;

    Command command{
        .type = roll < 60 ? CommandType::Limit : CommandType::Market,
        .key = {client_index + 1, order_id},
        .side = side,
        .price = 95 + static_cast<rialto::Price>(random() % 11),
        .quantity = 1 + static_cast<rialto::Quantity>(random() % 9),
    };
    if (variant == 1) {
        command.quantity = 0;
    } else if (variant == 2) {
        command.side = static_cast<rialto::Side>(2);
    } else if (variant == 3) {
        command.price = 0;
    }
    return command;
}

bool commandMatchesReference(const Command& command, rialto::OrderBook& book,
                             ReferenceBook& reference) {
    if (command.type == CommandType::Cancel) {
        const bool actual = book.cancelOrder(command.key);
        return actual == reference.cancel(command.key);
    }

    rialto::Quantity expected_remaining = command.quantity;
    if (command.type == CommandType::Limit) {
        rialto::LimitOrder order{command.key, command.side, command.price, command.quantity};
        const auto actual = book.matchLimitOrder(order);
        const auto expected = reference.submit(command.key, command.side, command.price,
                                               expected_remaining);
        return sameResult(actual, expected) && order.quantity == expected_remaining;
    }

    rialto::MarketOrder order{command.key, command.side, command.quantity};
    const auto actual = book.matchMarketOrder(order);
    const auto expected = reference.submit(command.key, command.side, std::nullopt,
                                           expected_remaining);
    return sameResult(actual, expected) && order.quantity == expected_remaining;
}

bool testCappedIndexKeepsBucketCount() {
    constexpr std::size_t capacity = 1'024;
    rialto::OrderBook book{capacity};
    const auto initial_buckets = rialto::OrderBookTestAccess::orderIndexBucketCount(book);
    for (rialto::OrderId id = 1; id <= capacity; ++id) {
        if (!book.addOrder({{1, id}, rialto::Side::Buy, 100, 10})) {
            std::cerr << "Expected order " << id << " to fit within the book's capacity.\n";
            return false;
        }
        if (rialto::OrderBookTestAccess::orderIndexBucketCount(book) != initial_buckets) {
            std::cerr << "Expected the order ID index to keep its bucket count after inserting order " << id << ".\n";
            return false;
        }
    }
    return book.atCapacity() && book.restingOrderCount() == capacity;
}

bool testSeededCommandSequence(bool use_pool) {
    constexpr std::uint32_t seed = 0x5249414c;
    constexpr std::size_t command_count = 10'000;
    std::mt19937 random{seed};
    ClientSequences client_sequences{};
    // At most one order can rest per command, so the pool cannot fill in this comparison.
    const auto capacity = use_pool ? std::optional{command_count} : std::nullopt;
    rialto::OrderBook book{capacity};
    ReferenceBook reference;

    for (std::size_t step = 1; step <= command_count; ++step) {
        const Command command = generateCommand(random, client_sequences, reference.restingOrders());
        if (!commandMatchesReference(command, book, reference)) {
            std::cerr << "Command result differs from the reference at seed " << seed
                      << ", command " << step << ", client " << command.key.client_id
                      << ", order " << command.key.order_id << ".\n";
            return false;
        }
        if (!rialto::OrderBookTestAccess::matchesRestingOrders(book, reference.canonicalOrders())) {
            std::cerr << "FIFO, remaining quantity, level total, or index differs at seed " << seed
                      << ", command " << step << ", client " << command.key.client_id
                      << ", order " << command.key.order_id << ".\n";
            return false;
        }
    }

    std::cout << "Differential test passed for " << command_count << " commands with seed "
              << seed << (use_pool ? " using the order pool.\n" : ".\n");
    return true;
}

} // namespace

int main() {
    const bool reference_ask_passed = testCrossingAskAgainstReference();
    const bool reference_buy_fill_passed = testBuyFillAgainstReference();
    const bool reference_sweep_passed = testLimitBuySweepAgainstReference();
    const bool bucket_count_passed = testCappedIndexKeepsBucketCount();
    const bool seeded_sequence_passed = testSeededCommandSequence(false);
    const bool pooled_sequence_passed = testSeededCommandSequence(true);
    if (!reference_ask_passed || !reference_buy_fill_passed || !reference_sweep_passed || !bucket_count_passed ||
        !seeded_sequence_passed || !pooled_sequence_passed) {
        return 1;
    }
    return 0;
}
