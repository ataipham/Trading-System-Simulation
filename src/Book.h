#ifndef UNTITLED2_ORDERBOOK_H
#define UNTITLED2_ORDERBOOK_H

/** @file Book.h
 *  @brief Limit order matching, execution receipts, and resting order queries.
 */

#include "Order.h"

#include <concepts>
#include <list>
#include <memory>
#include <queue>
#include <unordered_map>
#include <vector>

/** @brief Sequence number for an acceptance, fill, or resting event in one book. */
using EventSequence = std::uint64_t;

/** @brief Resulting state of the incoming order after one submission. */
enum class OrderStatus {
    Resting,         ///< All requested shares entered the book.
    PartiallyFilled, ///< Some shares executed and the rest entered the book.
    Filled,          ///< All requested shares executed.
};

/** @brief One match between an incoming and a resting order. */
struct Fill {
    OrderId incomingOrderId; ///< ID of the newly submitted order.
    OrderId restingOrderId;  ///< ID of the order already waiting in the book.
    PriceTicks priceTicks;   ///< Execution price in cents, taken from the resting order.
    int quantity;            ///< Number of shares executed in this match.
    EventSequence sequence;  ///< Position of this match in the book's event sequence.

    /** @return True when both fills have identical field values. */
    bool operator==(const Fill&) const = default;
};

/** @brief Result of one submission at the time the book processed it. */
struct ExecutionReceipt {
    OrderId orderId;                 ///< ID assigned to the incoming order.
    OrderStatus status;              ///< State of the incoming order after matching.
    int filledQuantity;              ///< Total number of shares executed.
    int remainingQuantity;           ///< Number of shares resting after submission.
    EventSequence acceptedSequence; ///< Sequence of the acceptance event.
    EventSequence finalSequence;    ///< Sequence of the last fill or resting event.
    std::vector<Fill> fills;          ///< Matches in execution order.

    /** @return True when both receipts, including their ordered fills, are equal. */
    bool operator==(const ExecutionReceipt&) const = default;
};

/** @brief Removal of the unfilled shares of one resting order. */
struct CancellationReceipt {
    OrderId orderId;
    int cancelledQuantity;
    EventSequence sequence;

    bool operator==(const CancellationReceipt&) const = default;
};

/**
 * @brief In-memory limit order book for one instrument.
 *
 * Matches the best price first and serves earlier submissions first at a tie.
 * Order IDs and event sequences start at one and belong to each book instance.
 * @note Callers must synchronize concurrent access that involves a write.
 */
class Book {
public:
    Book() = default;

    /** Copies the resting orders and builds an index pointing to the new queues. */
    Book(const Book& other);
    Book& operator=(const Book& other);
    Book(Book&&) noexcept = default;
    Book& operator=(Book&&) noexcept = default;

    /**
     * @brief Submits a limit order using an integer tick price.
     * @param type Buy or sell side.
     * @param price Positive limit price in cents.
     * @param quantity Positive number of shares to submit.
     * @return Assigned order ID, fills, and resting share count in a receipt.
     * @throws std::invalid_argument If the side, tick price, or share count is invalid.
     */
    [[nodiscard]] ExecutionReceipt submitLimitOrder(OrderType type, PriceTicks price, int quantity);

    /** @brief Rejects floating-point prices at compile time to prevent truncation to cents. */
    ExecutionReceipt submitLimitOrder(OrderType, std::floating_point auto, int) = delete;

    /**
     * @brief Submits a limit order using a dollar price.
     * @param type Buy or sell side.
     * @param price Positive dollar price representable in whole cents.
     * @param[in,out] quantity Requested shares on entry and resting shares on success.
     * @return Receipt for this submission.
     * @throws std::invalid_argument If the side, dollar price, or share count is invalid.
     */
    ExecutionReceipt placeOrder(OrderType type, double price, int& quantity);

    /**
     * @brief Matches an order and adds any remainder at the original limit price.
     * @param[in,out] order Order to submit. Receives the new ID and remaining shares on success.
     * @return Receipt containing each fill at the resting order's price.
     * @throws std::invalid_argument If the order's share count is zero or negative.
     */
    ExecutionReceipt placeOrder(Order& order);

    /**
     * @brief Removes an open order by ID while preserving the queue order of its neighbors.
     * @param id ID assigned when the order was accepted.
     * @return Removed quantity and event sequence, or std::nullopt if no open order exists.
     */
    [[nodiscard]] std::optional<CancellationReceipt> cancelOrder(OrderId id);

    /** @return Latest event sequence, or zero for a book that has processed no orders. */
    [[nodiscard]] EventSequence getLastSequence() const noexcept;

    /**
     * @brief Prints resting order IDs, quantities, and timestamps on both sides at one price.
     * @param price Dollar price to display.
     */
    void displayOrderAtPrice(double price) const;

    /**
     * @brief Looks up resting orders by exact dollar price.
     * @param type Side to inspect.
     * @param price Dollar price to look up.
     * @return Copies in arrival order, or an empty queue for an invalid price or absent level.
     */
    [[nodiscard]] std::queue<Order> getRestingOrdersAtPrice(OrderType type, double price) const;

    /**
     * @brief Looks up resting orders by exact tick price.
     * @param type Side to inspect.
     * @param price Price in cents to look up.
     * @return Copies in arrival order, or an empty queue if the level is absent.
     */
    [[nodiscard]] std::queue<Order> getRestingOrdersAtTicks(OrderType type, PriceTicks price) const;

    /**
     * @brief Reads the resting orders on one side of the book.
     * @param type Side to inspect.
     * @return Copies from best to worst price, then in arrival order within each level.
     */
    [[nodiscard]] std::vector<Order> getRestingOrders(OrderType type) const;

private:
    /** @brief FIFO list of resting orders at one tick price. */
    struct PriceLevel {
        PriceTicks price;
        // Keep the queue and its iterators stable as the price vector moves levels.
        std::unique_ptr<std::list<Order>> orders;
    };

    /** @brief Queue and node containing an open order. */
    struct OpenOrder {
        std::list<Order>* queue = nullptr;
        std::list<Order>::iterator order;
    };

    // Keep the best price at the back so matching can pop exhausted levels.
    std::vector<PriceLevel> bids; // Ascending price.
    std::vector<PriceLevel> asks; // Descending price.
    std::unordered_map<OrderId, OpenOrder> openOrders;
    // Order IDs also encode arrival order. The event sequence includes acceptance,
    // each fill, and a resting event when an order has remaining shares.
    OrderId nextOrderId = 1;
    EventSequence nextEventSequence = 1;

    /**
     * @brief Appends a copy of an order to its price level, creating the level if needed.
     * @param order Accepted order with shares left to rest.
     */
    void addRestingOrder(const Order& order);
};

#endif // UNTITLED2_ORDERBOOK_H
