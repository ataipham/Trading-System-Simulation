#pragma once

#include "../test/support/ReferenceBook.h"

#include <chrono>
#include <map>

namespace book_test {

// Benchmark alternative with ordered price levels and the same two-pass fill application.
class MapBook {
public:
    ExecutionReceipt submitLimitOrder(OrderType side, PriceTicks price, int quantity) {
        const auto now = std::chrono::system_clock::now();
        const bool buy = side == OrderType::Buy;
        auto& opposite = buy ? asks_ : bids_;
        ExecutionReceipt receipt{nextId_, OrderStatus::Resting, 0, quantity, nextSequence_, nextSequence_, {}};
        for (const auto& [levelPrice, queue] : opposite) {
            if (receipt.remainingQuantity == 0 || (buy ? levelPrice > price : levelPrice < price)) break;
            for (const auto& resting : queue) {
                const int matched = std::min(resting.quantity, receipt.remainingQuantity);
                receipt.fills.push_back({nextId_, resting.id, levelPrice, matched, ++receipt.finalSequence});
                receipt.remainingQuantity -= matched;
                if (receipt.remainingQuantity == 0) break;
            }
        }

        receipt.filledQuantity = quantity - receipt.remainingQuantity;
        if (receipt.remainingQuantity == 0) {
            receipt.status = OrderStatus::Filled;
        } else {
            auto& own = buy ? bids_ : asks_;
            own[price].push_back({{nextId_, side, price, receipt.remainingQuantity}, now});
            ++receipt.finalSequence;
            if (receipt.filledQuantity > 0) receipt.status = OrderStatus::PartiallyFilled;
        }

        auto level = opposite.begin();
        for (const auto& fill : receipt.fills) {
            auto& queue = level->second;
            queue.front().quantity -= fill.quantity;
            if (queue.front().quantity == 0) queue.pop_front();
            if (queue.empty()) level = opposite.erase(level);
        }
        ++nextId_;
        nextSequence_ = receipt.finalSequence + 1;
        return receipt;
    }

    std::optional<CancellationReceipt> cancelOrder(OrderId id) {
        for (auto* levels : {&bids_, &asks_}) {
            for (auto level = levels->begin(); level != levels->end(); ++level) {
                auto& queue = level->second;
                const auto order = std::ranges::find(queue, id, &RestingOrder::id);
                if (order == queue.end()) continue;
                const int quantity = order->quantity;
                queue.erase(order);
                if (queue.empty()) levels->erase(level);
                return CancellationReceipt{id, quantity, nextSequence_++};
            }
        }
        return std::nullopt;
    }

    std::vector<RestingOrder> snapshot() const {
        std::vector<RestingOrder> result;
        for (const auto* levels : {&bids_, &asks_}) {
            for (const auto& [price, queue] : *levels) {
                result.insert(result.end(), queue.begin(), queue.end());
            }
        }
        return result;
    }

private:
    struct Entry : RestingOrder {
        std::chrono::system_clock::time_point timestamp;
    };
    struct PricePriority {
        bool descending;
        bool operator()(PriceTicks a, PriceTicks b) const { return descending ? a > b : a < b; }
    };
    using Levels = std::map<PriceTicks, std::list<Entry>, PricePriority>;
    Levels bids_{PricePriority{true}};
    Levels asks_{PricePriority{false}};
    OrderId nextId_ = 1;
    EventSequence nextSequence_ = 1;
};

}
