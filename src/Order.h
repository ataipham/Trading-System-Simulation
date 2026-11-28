#ifndef UNTITLED2_ORDER_H
#define UNTITLED2_ORDER_H

#include <cstdint>
#include <optional>

using PriceTicks = std::int64_t;
using OrderId = std::uint64_t;

enum class OrderType {
    Buy = 0,
    Sell = 1,
};

class Order {
public:
    Order(OrderType type, double price, int quantity);

    // The book assigns an ID at submission. A draft has ID zero.
    [[nodiscard]] OrderId get_id() const;
    [[nodiscard]] double get_price() const;
    [[nodiscard]] PriceTicks get_price_ticks() const;
    [[nodiscard]] int get_quantity() const;
    [[nodiscard]] OrderType get_type() const;
    [[nodiscard]] std::uint64_t get_timestamp() const;

    void set_quantity(int quantity) noexcept;

private:
    friend class Book;

    struct InTicks {};
    Order(OrderType type, PriceTicks price, int quantity, InTicks);
    static std::optional<PriceTicks> ticksFromDollars(double price);

    OrderId id = 0;
    PriceTicks price;
    int quantity;
    OrderType type;
    std::uint64_t timestamp;
};

#endif // UNTITLED2_ORDER_H
