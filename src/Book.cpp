/** @file Book.cpp
 *  @brief Implements matching, price level lookup, and book queries.
 */
#include "Book.h"

#include <algorithm>
#include <deque>
#include <iostream>
#include <stdexcept>

namespace {
/**
 * @brief Finds a price level or the position where it belongs in the sorted vector.
 * @param levels Price levels sorted in the direction given by descending.
 * @param price Target price in cents.
 * @param descending True for bids sorted high to low, false for asks sorted low to high.
 * @return Iterator to the first level that can follow price in the requested order,
 *         including the matching level if present, or levels.end().
 */
auto findPriceLevel(auto& levels, PriceTicks price, bool descending) {
    return std::lower_bound(levels.begin(), levels.end(), price,
        [descending](const auto& level, PriceTicks target) {
            return descending ? level.price > target : level.price < target;
        });
}
}

ExecutionReceipt Book::submitLimitOrder(OrderType type, PriceTicks price, int quantity) {
    Order order(type, price, quantity, Order::InTicks{});
    return placeOrder(order);
}

ExecutionReceipt Book::placeOrder(OrderType type, double price, int& quantity) {
    Order order(type, price, quantity);
    auto receipt = placeOrder(order);
    quantity = receipt.remainingQuantity;
    return receipt;
}

ExecutionReceipt Book::placeOrder(Order& order) {
    if (order.get_quantity() <= 0) {
        throw std::invalid_argument("A submitted order needs a positive quantity");
    }

    const bool isBuy = order.get_type() == OrderType::Buy;
    const PriceTicks limit = order.get_price_ticks();
    auto& opposite = isBuy ? asks : bids;
    ExecutionReceipt receipt{
        .orderId = nextOrderId,
        .status = OrderStatus::Resting,
        .filledQuantity = 0,
        .remainingQuantity = order.get_quantity(),
        .acceptedSequence = nextEventSequence,
        .finalSequence = nextEventSequence,
        .fills = {},
    };

    // Prepare the receipt and allocate any resting remainder before consuming orders.
    for (const auto& level : opposite) {
        if (receipt.remainingQuantity == 0 || (isBuy ? level.price > limit : level.price < limit)) {
            break;
        }
        for (const auto& resting : level.orders) {
            const int quantity = std::min(receipt.remainingQuantity, resting.get_quantity());
            receipt.fills.push_back({
                receipt.orderId, resting.get_id(), level.price, quantity, ++receipt.finalSequence,
            });
            receipt.remainingQuantity -= quantity;
            if (receipt.remainingQuantity == 0) {
                break;
            }
        }
    }

    receipt.filledQuantity = order.get_quantity() - receipt.remainingQuantity;
    Order accepted = order;
    accepted.id = receipt.orderId;
    accepted.set_quantity(receipt.remainingQuantity);
    if (receipt.remainingQuantity > 0) {
        addRestingOrder(accepted);
        ++receipt.finalSequence;
        if (receipt.filledQuantity > 0) {
            receipt.status = OrderStatus::PartiallyFilled;
        }
    } else {
        receipt.status = OrderStatus::Filled;
    }

    // Apply the recorded fills in the same order as the first pass.
    auto level = opposite.begin();
    for (const auto& fill : receipt.fills) {
        auto& resting = level->orders.front();
        if (resting.get_quantity() == fill.quantity) {
            level->orders.pop_front();
            if (level->orders.empty()) {
                ++level;
            }
        } else {
            resting.set_quantity(resting.get_quantity() - fill.quantity);
        }
    }
    // The end of this range is the first surviving level, or opposite.end().
    opposite.erase(opposite.begin(), level);

    order = accepted;
    ++nextOrderId;
    nextEventSequence = receipt.finalSequence + 1;
    return receipt;
}

std::optional<CancellationReceipt> Book::cancelOrder(OrderId id) {
    for (auto* side : {&bids, &asks}) {
        for (auto level = side->begin(); level != side->end(); ++level) {
            const auto order = std::find_if(level->orders.begin(), level->orders.end(),
                [id](const Order& resting) { return resting.get_id() == id; });
            if (order == level->orders.end()) {
                continue;
            }

            const int quantity = order->get_quantity();
            level->orders.erase(order);
            if (level->orders.empty()) {
                side->erase(level);
            }
            return CancellationReceipt{id, quantity, nextEventSequence++};
        }
    }
    return std::nullopt;
}

EventSequence Book::getLastSequence() const noexcept {
    return nextEventSequence - 1;
}

void Book::addRestingOrder(const Order& order) {
    const bool isBuy = order.get_type() == OrderType::Buy;
    auto& levels = isBuy ? bids : asks;
    const PriceTicks price = order.get_price_ticks();
    const auto level = findPriceLevel(levels, price, isBuy);
    if (level != levels.end() && level->price == price) {
        level->orders.push_back(order);
    } else {
        levels.insert(level, PriceLevel{price, {order}});
    }
}

std::queue<Order> Book::getRestingOrdersAtPrice(OrderType type, double price) const {
    const auto ticks = Order::ticksFromDollars(price);
    return ticks ? getRestingOrdersAtTicks(type, *ticks) : std::queue<Order>{};
}

std::queue<Order> Book::getRestingOrdersAtTicks(OrderType type, PriceTicks price) const {
    const bool isBuy = type == OrderType::Buy;
    const auto& levels = isBuy ? bids : asks;
    const auto level = findPriceLevel(levels, price, isBuy);
    if (level == levels.end() || level->price != price) {
        return {};
    }
    return std::queue<Order>(std::deque<Order>(level->orders.begin(), level->orders.end()));
}

std::vector<Order> Book::getRestingOrders(OrderType type) const {
    const auto& levels = type == OrderType::Buy ? bids : asks;
    std::vector<Order> orders;
    for (const auto& level : levels) {
        orders.insert(orders.end(), level.orders.begin(), level.orders.end());
    }
    return orders;
}

void Book::displayOrderAtPrice(double price) const {
    bool found = false;
    for (const auto type : {OrderType::Buy, OrderType::Sell}) {
        auto orders = getRestingOrdersAtPrice(type, price);
        if (orders.empty()) {
            continue;
        }
        found = true;
        const char* side = type == OrderType::Buy ? "Bids" : "Asks";
        std::cout << "--- " << side << " at " << price << " ---\n";
        while (!orders.empty()) {
            const auto& order = orders.front();
            std::cout << "ID: " << order.get_id() << " | Qty: " << order.get_quantity()
                      << " | Time: " << order.get_timestamp() << '\n';
            orders.pop();
        }
    }
    if (!found) {
        std::cout << "No orders found at price " << price << '\n';
    }
}
