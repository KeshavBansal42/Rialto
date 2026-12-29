#pragma once

#include "order_pool.hpp"
#include "types.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <list>
#include <map>
#include <unordered_map>
#include <functional>
#include <algorithm>
#include <variant>
#include <vector>

namespace rialto
{
    struct BookLevel {
        Price price;
        std::uint64_t quantity;

        bool operator==(const BookLevel&) const = default;
    };

    struct BookSnapshot {
        std::vector<BookLevel> bids;
        std::vector<BookLevel> asks;

        bool operator==(const BookSnapshot&) const = default;
    };

    struct OrderBook
    {
    private:
        friend struct OrderBookTestAccess;

        using StoredOrder = std::variant<LimitOrder, OrderPool::SlotIndex>;
        using OrderList = std::list<StoredOrder>;

        struct PriceLevel {
            OrderList orders;
            std::uint64_t total_quantity = 0;
        };

        struct OrderLocation {
            Side side;
            Price price;
            OrderList::iterator order_it;
        };

        std::map<Price, PriceLevel> asks_;

        std::map<Price, PriceLevel, std::greater<Price>> bids_;

        std::unordered_map<OrderKey, OrderLocation, OrderKeyHash> order_index_;

        std::map<ClientId, OrderId> last_accepted_id_;

        std::optional<OrderPool> order_pool_;

        const LimitOrder& orderAt(const StoredOrder& entry) const {
            if (const auto* index = std::get_if<OrderPool::SlotIndex>(&entry)) {
                return *order_pool_->get(*index);
            }
            return std::get<LimitOrder>(entry);
        }

        LimitOrder& orderAt(StoredOrder& entry) {
            if (const auto* index = std::get_if<OrderPool::SlotIndex>(&entry)) {
                return *order_pool_->get(*index);
            }
            return std::get<LimitOrder>(entry);
        }

        void eraseOrder(PriceLevel& level, OrderList::iterator order_it) {
            const auto* slot = std::get_if<OrderPool::SlotIndex>(&*order_it);
            const auto index = slot ? std::optional{*slot} : std::nullopt;
            level.orders.erase(order_it);
            if (index) {
                (void)order_pool_->release(*index);
            }
        }

        void appendOrder(auto& levels, const LimitOrder& order) {
            auto [level_it, created] = levels.try_emplace(order.price);
            auto& level = level_it->second;
            auto order_it = level.orders.end();
            try {
                order_it = level.orders.insert(level.orders.end(), order);
                order_index_.emplace(order.key, OrderLocation{order.side, order.price, order_it});
            } catch (...) {
                if (order_it != level.orders.end()) {
                    level.orders.erase(order_it);
                }
                if (created) {
                    levels.erase(level_it);
                }
                throw;
            }
            // All allocating insertions succeeded. Capacity was checked before appending.
            if (order_pool_) {
                *order_it = *order_pool_->tryStore(order);
            }
            level.total_quantity += order.quantity;
        }

        std::optional<Trade> matchBuyAtBestAsk(const OrderKey& key, Quantity& quantity, std::optional<Price> price) {
            if (quantity == 0 || asks_.empty()) {
                return std::nullopt;
            }

            auto level_it = asks_.begin();
            if (price.has_value() && price < level_it->first) {
                return std::nullopt;
            }

            PriceLevel& level = level_it->second;
            LimitOrder& resting_sell = orderAt(level.orders.front());
            const Quantity fill_quantity = std::min(quantity, resting_sell.quantity);
            if (fill_quantity == 0) {
                return std::nullopt;
            }

            quantity -= fill_quantity;
            resting_sell.quantity -= fill_quantity;
            level.total_quantity -= fill_quantity;

            const Trade trade{
                .buy_key = key,
                .sell_key = resting_sell.key,
                .quantity = fill_quantity,
                .price = resting_sell.price,
                .buy_remaining = quantity,
                .sell_remaining = resting_sell.quantity,
            };

            if (resting_sell.quantity == 0) {
                order_index_.erase(trade.sell_key);
                eraseOrder(level, level.orders.begin());
                if (level.orders.empty()) {
                    asks_.erase(level_it);
                }
            }

            return trade;
        }

        std::optional<Trade> matchSellAtBestBid(const OrderKey& key, Quantity& quantity, std::optional<Price> price) {
            if (quantity == 0 || bids_.empty()) {
                return std::nullopt;
            }

            auto level_it = bids_.begin();
            if (price.has_value() && price > level_it->first) {
                return std::nullopt;
            }

            PriceLevel& level = level_it->second;
            LimitOrder& resting_buy = orderAt(level.orders.front());
            const Quantity fill_quantity = std::min(quantity, resting_buy.quantity);
            if (fill_quantity == 0) {
                return std::nullopt;
            }

            quantity -= fill_quantity;
            resting_buy.quantity -= fill_quantity;
            level.total_quantity -= fill_quantity;

            const Trade trade{
                .buy_key = resting_buy.key,
                .sell_key = key,
                .quantity = fill_quantity,
                .price = resting_buy.price,
                .buy_remaining = resting_buy.quantity,
                .sell_remaining = quantity,
            };

            if (resting_buy.quantity == 0) {
                order_index_.erase(trade.buy_key);
                eraseOrder(level, level.orders.begin());
                if (level.orders.empty()) {
                    bids_.erase(level_it);
                }
            }

            return trade;
        }

        std::vector<Trade> matchIncoming(const OrderKey& key, Side side, Quantity& remaining_quantity, std::optional<Price> limit_price) {
            std::vector<Trade> trades;
            while(true) {
                std::optional<Trade> trade;
                if(side == Side::Buy) {
                    trade = matchBuyAtBestAsk(key, remaining_quantity, limit_price);
                } else {
                    trade = matchSellAtBestBid(key, remaining_quantity, limit_price);
                }
                if(!trade.has_value()) break;
                trades.push_back(trade.value());
            }
            return trades;
        }

    public:
        OrderBook() = default;

        explicit OrderBook(std::optional<std::size_t> resting_order_limit) {
            if (resting_order_limit) {
                order_pool_.emplace(*resting_order_limit);
            }
        }

        OrderBook(const OrderBook&) = delete;

        OrderBook& operator=(const OrderBook&) = delete;

        bool empty() const {
            return bids_.empty() && asks_.empty();
        }

        std::size_t restingOrderCount() const {
            return order_index_.size();
        }

        bool atCapacity() const {
            return order_pool_ && order_pool_->full();
        }

        BookSnapshot snapshot(std::size_t depth) const {
            const auto copy_levels = [depth](const auto& levels) {
                const auto count = std::min(depth, levels.size());
                std::vector<BookLevel> result;
                result.reserve(count);

                auto it = levels.begin();
                for (std::size_t index = 0; index < count; ++index, ++it) {
                    result.push_back({it->first, it->second.total_quantity});
                }
                return result;
            };

            return {copy_levels(bids_), copy_levels(asks_)};
        }

        bool addOrder(const LimitOrder &order) {
            if (order.quantity == 0 || order.price <= 0 || atCapacity() || order_index_.contains(order.key)) {
                return false;
            }

            if (order.side == Side::Buy) {
                appendOrder(bids_, order);
            } else if (order.side == Side::Sell) {
                appendOrder(asks_, order);
            } else {
                return false;
            }
            return true;
        }

        std::optional<Price> bestAsk() const {
            std::optional<Price> best_ask;

            if(asks_.empty()) return best_ask;

            best_ask = asks_.begin() -> first;

            return best_ask;
        }

        std::optional<Price> bestBid() const {
            std::optional<Price> best_bid;

            if(bids_.empty()) return best_bid;

            best_bid = bids_.begin() -> first;

            return best_bid;
        }

        std::uint64_t levelQuantityAt(Side side, Price price) const {
            const auto quantity_at = [price](const auto& levels) -> std::uint64_t {
                const auto it = levels.find(price);
                return it == levels.end() ? 0 : it->second.total_quantity;
            };
            return side == Side::Buy ? quantity_at(bids_) : quantity_at(asks_);
        }

        std::uint64_t askQuantityAt(Price price) const {
            return levelQuantityAt(Side::Sell, price);
        }

        bool cancelOrder(const OrderKey& key) {
            auto location_it = order_index_.find(key);
            if(location_it == order_index_.end()) return false;

            OrderLocation location = location_it->second;

            auto erase_from = [&](auto& levels) {
                auto level_it = levels.find(location.price);

                if(level_it == levels.end()) return false;

                PriceLevel& level = (*level_it).second;

                level.total_quantity -= orderAt(*location.order_it).quantity;
                order_index_.erase(location_it);
                eraseOrder(level, location.order_it);
                if(level.orders.empty()) levels.erase(level_it);

                return true;
            };

            if(location.side == Side::Buy) return erase_from(bids_);
            else return erase_from(asks_);
        }

        bool hasOrder(const OrderKey& key) const {
            return order_index_.contains(key);
        }

        bool orderIdAvailable(const OrderKey& key) const {
            if (hasOrder(key)) {
                return false;
            }
            const auto last = last_accepted_id_.find(key.client_id);
            return last == last_accepted_id_.end() || last->second < key.order_id;
        }

        std::optional<LimitOrder> restingOrder(const OrderKey& key) const {
            const auto location = order_index_.find(key);
            if (location == order_index_.end()) {
                return std::nullopt;
            }
            return orderAt(*location->second.order_it);
        }

        bool wouldCross(const LimitOrder& order) const {
            if(order.side == Side::Buy) {
                auto best_ask = bestAsk();
                if(!best_ask.has_value()) return false;
                if(order.price >= best_ask.value()) return true;
            } else {
                auto best_bid = bestBid();
                if(!best_bid.has_value()) return false;
                if(order.price <= best_bid.value()) return true;
            }
            return false;
        }

        std::optional<Trade> matchBuyOnce(LimitOrder& order) {
            if (order.side != Side::Buy) {
                return std::nullopt;
            }

            return matchBuyAtBestAsk(order.key, order.quantity, order.price);
        }

        std::optional<Trade> matchSellOnce(LimitOrder& order) {
            if (order.side != Side::Sell) {
                return std::nullopt;
            }

            return matchSellAtBestBid(order.key, order.quantity, order.price);
        }

        std::optional<std::vector<Trade>> matchLimitOrder(LimitOrder& order) {
            if (order.quantity == 0 || order.price <= 0 || (order.side != Side::Buy && order.side != Side::Sell) ||
                atCapacity() || !orderIdAvailable(order.key)) {
                return std::nullopt;
            }
            std::vector<Trade> trades = matchIncoming(order.key, order.side, order.quantity, order.price);
            if(order.quantity>0) addOrder(order);
            last_accepted_id_[order.key.client_id] = order.key.order_id;
            return trades;
        }

        std::optional<Trade> matchMarketBuyOnce(MarketOrder& order) {
            if(order.side == Side::Buy) return matchBuyAtBestAsk(order.key, order.quantity, std::nullopt);
            return std::nullopt;
        }

        std::optional<Trade> matchMarketSellOnce(MarketOrder& order) {
            if(order.side == Side::Sell) return matchSellAtBestBid(order.key, order.quantity, std::nullopt);
            return std::nullopt;
        }

        std::optional<std::vector<Trade>> matchMarketOrder(MarketOrder& order) {
            if (order.quantity == 0 || (order.side != Side::Buy && order.side != Side::Sell) ||
                !orderIdAvailable(order.key)) {
                return std::nullopt;
            }
            std::vector<Trade> trades = matchIncoming(order.key, order.side, order.quantity, std::nullopt);
            last_accepted_id_[order.key.client_id] = order.key.order_id;
            return trades;
        }
    };
}
