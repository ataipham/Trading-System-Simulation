#ifndef UNTITLED2_ORDERBOOK_H
#define UNTITLED2_ORDERBOOK_H

#include "Order.h"

#include <concepts>
#include <list>
#include <queue>
#include <vector>

using EventSequence = std::uint64_t;

enum class OrderStatus {
    Resting,
    PartiallyFilled,
    Filled,
};

struct Fill {
    OrderId incomingOrderId;
    OrderId restingOrderId;
    PriceTicks priceTicks;
    int quantity;
    EventSequence sequence;

    bool operator==(const Fill&) const = default;
};

struct ExecutionReceipt {
    OrderId orderId;
    OrderStatus status;
    int filledQuantity;
    int remainingQuantity;
    EventSequence acceptedSequence;
    EventSequence finalSequence;
    std::vector<Fill> fills;

    bool operator==(const ExecutionReceipt&) const = default;
};

class Book {
public:
    [[nodiscard]] ExecutionReceipt submitLimitOrder(OrderType type, PriceTicks price, int quantity);
    // Prevent a dollar price such as 99.05 from being truncated to 99 ticks.
    ExecutionReceipt submitLimitOrder(OrderType, std::floating_point auto, int) = delete;

    // Dollar-based adapters preserve the caller's remaining quantity.
    ExecutionReceipt placeOrder(OrderType type, double price, int& quantity);
    ExecutionReceipt placeOrder(Order& order);
    void displayOrderAtPrice(double price) const;

    [[nodiscard]] std::queue<Order> getRestingOrdersAtPrice(OrderType type, double price) const;
    [[nodiscard]] std::queue<Order> getRestingOrdersAtTicks(OrderType type, PriceTicks price) const;
    [[nodiscard]] std::vector<Order> getRestingOrders(OrderType type) const;

private:
    struct PriceLevel {
        PriceTicks price;
        std::list<Order> orders;
    };

    std::vector<PriceLevel> bids;
    std::vector<PriceLevel> asks;
    // Order IDs also encode arrival order. The event sequence includes acceptance,
    // each fill, and a resting event when an order has remaining shares.
    OrderId nextOrderId = 1;
    EventSequence nextEventSequence = 1;

    void addRestingOrder(const Order& order);
};

#endif // UNTITLED2_ORDERBOOK_H
