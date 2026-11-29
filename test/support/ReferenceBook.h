#pragma once

#include "Book.h"

#include <algorithm>
#include <variant>

namespace book_test {

struct Place {
    OrderType side;
    PriceTicks price;
    int quantity;
};

struct Cancel { OrderId id; };
using Command = std::variant<Place, Cancel>;
using Result = std::variant<ExecutionReceipt, std::optional<CancellationReceipt>>;

struct RestingOrder {
    OrderId id;
    OrderType side;
    PriceTicks price;
    int quantity;
    bool operator==(const RestingOrder&) const = default;
};

// Scan every resting order for each fill. Arrival order is the vector's insertion order.
class ReferenceBook {
public:
    ExecutionReceipt submitLimitOrder(OrderType side, PriceTicks limit, int quantity) {
        const auto id = nextId_++;
        const auto accepted = ++sequence_;
        ExecutionReceipt result{id, OrderStatus::Resting, 0, quantity, accepted, accepted, {}};
        while (result.remainingQuantity > 0) {
            auto best = orders_.end();
            for (auto current = orders_.begin(); current != orders_.end(); ++current) {
                if (current->side == side) continue;
                const bool buy = side == OrderType::Buy;
                if (buy ? current->price > limit : current->price < limit) continue;
                if (best == orders_.end() || (buy ? current->price < best->price : current->price > best->price)) {
                    best = current;
                }
            }
            if (best == orders_.end()) break;

            const int filled = std::min(best->quantity, result.remainingQuantity);
            result.fills.push_back({id, best->id, best->price, filled, ++sequence_});
            result.remainingQuantity -= filled;
            best->quantity -= filled;
            if (best->quantity == 0) orders_.erase(best);
        }
        result.filledQuantity = quantity - result.remainingQuantity;
        if (result.remainingQuantity == 0) {
            result.status = OrderStatus::Filled;
        } else {
            if (result.filledQuantity != 0) result.status = OrderStatus::PartiallyFilled;
            orders_.push_back({id, side, limit, result.remainingQuantity});
            ++sequence_;
        }
        result.finalSequence = sequence_;
        return result;
    }

    std::optional<CancellationReceipt> cancelOrder(OrderId id) {
        const auto order = std::ranges::find(orders_, id, &RestingOrder::id);
        if (order == orders_.end()) return std::nullopt;
        const int quantity = order->quantity;
        orders_.erase(order);
        return CancellationReceipt{id, quantity, ++sequence_};
    }

    const std::vector<RestingOrder>& byArrival() const { return orders_; }

    std::vector<RestingOrder> snapshot() const {
        auto result = orders_;
        std::stable_sort(result.begin(), result.end(), [](const auto& lhs, const auto& rhs) {
            if (lhs.side != rhs.side) return lhs.side == OrderType::Buy;
            return lhs.side == OrderType::Buy ? lhs.price > rhs.price : lhs.price < rhs.price;
        });
        return result;
    }

private:
    std::vector<RestingOrder> orders_;
    OrderId nextId_ = 1;
    EventSequence sequence_ = 0;
};

template <typename Engine>
Result apply(Engine& engine, const Command& command) {
    if (const auto* order = std::get_if<Place>(&command)) {
        return engine.submitLimitOrder(order->side, order->price, order->quantity);
    }
    return engine.cancelOrder(std::get<Cancel>(command).id);
}

inline std::vector<RestingOrder> snapshot(const Book& book) {
    std::vector<RestingOrder> result;
    for (const auto side : {OrderType::Buy, OrderType::Sell}) {
        for (const auto& order : book.getRestingOrders(side)) {
            result.push_back({order.get_id(), side, order.get_price_ticks(), order.get_quantity()});
        }
    }
    return result;
}

}
