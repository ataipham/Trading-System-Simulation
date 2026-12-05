/** @file Book.cpp
 *  @brief Implements matching, price level lookup, and book queries.
 */
#include "Book.h"

#include <algorithm>
#include <deque>
#include <iostream>
#include <iterator>
#include <ranges>
#include <stdexcept>
#include <utility>

namespace {
/**
 * @brief Finds a price level or the position where it belongs in the sorted vector.
 * @param levels Price levels sorted from worst to best.
 * @param price Target price in cents.
 * @param isBuy True for ascending bids, false for descending asks.
 * @return Iterator to the first level that can follow price in the requested order,
 *         including the matching level if present, or levels.end().
 */
auto findPriceLevel(auto& levels, PriceTicks price, bool isBuy) {
    return std::lower_bound(levels.begin(), levels.end(), price,
        [isBuy](const auto& level, PriceTicks target) {
            return isBuy ? level.price < target : level.price > target;
        });
}
}

Book::Book(const Book& other)
    : nextOrderId(other.nextOrderId), nextEventSequence(other.nextEventSequence) {
    bids.reserve(other.bids.size());
    asks.reserve(other.asks.size());
    openOrders.reserve(other.openOrders.size());
    for (const auto* levels : {&other.bids, &other.asks}) {
        for (const auto& level : *levels) {
            for (const auto& order : *level.orders) {
                addRestingOrder(order);
            }
        }
    }
}

Book& Book::operator=(const Book& other) {
    if (this != &other) {
        *this = Book(other);
    }
    return *this;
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
    for (const auto& level : std::views::reverse(opposite)) {
        if (receipt.remainingQuantity == 0 || (isBuy ? level.price > limit : level.price < limit)) {
            break;
        }
        for (const auto& resting : *level.orders) {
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
    for (const auto& fill : receipt.fills) {
        auto& orders = *opposite.back().orders;
        auto& resting = orders.front();
        if (resting.get_quantity() == fill.quantity) {
            openOrders.erase(resting.get_id());
            orders.pop_front();
            if (orders.empty()) {
                opposite.pop_back();
            }
        } else {
            resting.set_quantity(resting.get_quantity() - fill.quantity);
        }
    }

    order = accepted;
    ++nextOrderId;
    nextEventSequence = receipt.finalSequence + 1;
    return receipt;
}

std::optional<CancellationReceipt> Book::cancelOrder(OrderId id) {
    const auto entry = openOrders.find(id);
    if (entry == openOrders.end()) {
        return std::nullopt;
    }

    const auto& [queue, order] = entry->second;
    const int quantity = order->get_quantity();
    if (queue->size() == 1) {
        const bool isBuy = order->get_type() == OrderType::Buy;
        auto& levels = isBuy ? bids : asks;
        const auto level = findPriceLevel(levels, order->get_price_ticks(), isBuy);
        openOrders.erase(entry);
        levels.erase(level);
    } else {
        queue->erase(order);
        openOrders.erase(entry);
    }
    return CancellationReceipt{id, quantity, nextEventSequence++};
}

EventSequence Book::getLastSequence() const noexcept {
    return nextEventSequence - 1;
}

void Book::addRestingOrder(const Order& order) {
    const bool isBuy = order.get_type() == OrderType::Buy;
    auto& levels = isBuy ? bids : asks;
    const PriceTicks price = order.get_price_ticks();
    auto level = findPriceLevel(levels, price, isBuy);
    const auto entry = openOrders.try_emplace(order.get_id()).first;
    try {
        if (level != levels.end() && level->price == price) {
            level->orders->push_back(order);
        } else {
            auto orders = std::make_unique<std::list<Order>>(1, order);
            level = levels.insert(level, PriceLevel{price, std::move(orders)});
        }
    } catch (...) {
        openOrders.erase(entry);
        throw;
    }
    entry->second = {level->orders.get(), std::prev(level->orders->end())};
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
    return std::queue<Order>(std::deque<Order>(level->orders->begin(), level->orders->end()));
}

std::vector<Order> Book::getRestingOrders(OrderType type) const {
    const auto& levels = type == OrderType::Buy ? bids : asks;
    std::size_t count = 0;
    for (const auto& level : levels) {
        count += level.orders->size();
    }
    std::vector<Order> orders;
    orders.reserve(count);
    for (const auto& level : std::views::reverse(levels)) {
        for (const auto& order : *level.orders) {
            orders.push_back(order);
        }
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
