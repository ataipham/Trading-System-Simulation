#ifndef UNTITLED2_ORDER_H
#define UNTITLED2_ORDER_H

/** @file Order.h
 *  @brief Order data, price units, and the order construction interface.
 */

#include <cstdint>
#include <optional>

/** @brief Integer price in US cents. For example, 9905 represents $99.05. */
using PriceTicks = std::int64_t;

/** @brief Identifier assigned within a book. Zero identifies a draft. */
using OrderId = std::uint64_t;

/** @brief Side of a limit order. */
enum class OrderType {
    Buy = 0,  ///< Buy at or below the limit price.
    Sell = 1, ///< Sell at or above the limit price.
};

/**
 * @brief A limit order with a side, price, and remaining share count.
 *
 * Orders start as drafts. Book assigns an ID at submission and stores its
 * own copy of any remaining shares. The timestamp records construction time.
 */
class Order {
public:
    /**
     * @brief Constructs a draft from a dollar price.
     * @param type Buy or sell side.
     * @param price Positive dollar price representable in whole cents.
     * @param quantity Initial number of shares. A draft can hold zero shares.
     * @throws std::invalid_argument If the side, price, or share count is invalid.
     */
    Order(OrderType type, double price, int quantity);

    /** @return Book-assigned order ID, or zero before submission. */
    [[nodiscard]] OrderId get_id() const { return id; }

    /** @return Limit price in dollars. */
    [[nodiscard]] double get_price() const { return static_cast<double>(price) / 100.0; }

    /** @return Exact limit price in integer cents. */
    [[nodiscard]] PriceTicks get_price_ticks() const { return price; }

    /** @return Number of shares remaining on this order object. */
    [[nodiscard]] int get_quantity() const { return quantity; }

    /** @return Buy or sell side. */
    [[nodiscard]] OrderType get_type() const { return type; }

    /** @return Construction time in microseconds since the system clock epoch. */
    [[nodiscard]] std::uint64_t get_timestamp() const { return timestamp; }

    /**
     * @brief Updates this order's remaining share count.
     * @param quantity New share count. A negative value is clamped to zero.
     */
    void set_quantity(int quantity) noexcept { this->quantity = quantity < 0 ? 0 : quantity; }

private:
    friend class Book;

    /** @brief Tag that selects the constructor receiving an integer tick price. */
    struct InTicks {};

    /**
     * @brief Constructs and timestamps a draft from a price already in ticks.
     * @param type Buy or sell side.
     * @param price Positive limit price in cents.
     * @param quantity Nonnegative number of shares.
     * @throws std::invalid_argument If the side, tick price, or share count is invalid.
     */
    Order(OrderType type, PriceTicks price, int quantity, InTicks);

    /**
     * @brief Converts a dollar price to whole cents and checks the round trip.
     * @param price Dollar price to convert.
     * @return Integer cents, or std::nullopt if the input cannot be accepted.
     */
    static std::optional<PriceTicks> ticksFromDollars(double price);

    OrderId id = 0;
    PriceTicks price;
    int quantity;
    OrderType type;
    std::uint64_t timestamp;
};

#endif // UNTITLED2_ORDER_H
