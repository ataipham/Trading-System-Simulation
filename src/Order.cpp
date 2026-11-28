//
// Created by ataip on 6/24/2026.
//
/** @file Order.cpp
 *  @brief Implements order validation, price conversion, and accessors.
 */
#include "Order.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>

Order::Order(OrderType type, double price, int quantity)
    : Order(type, ticksFromDollars(price).value_or(0), quantity, InTicks{}) {}

Order::Order(OrderType type, PriceTicks price, int quantity, InTicks)
    : price(price), quantity(quantity), type(type),
      timestamp(std::chrono::duration_cast<std::chrono::microseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count()) {
    if (price <= 0 || quantity < 0 || (type != OrderType::Buy && type != OrderType::Sell)) {
        throw std::invalid_argument("Invalid order");
    }
}

std::optional<PriceTicks> Order::ticksFromDollars(double price) {
    if (!std::isfinite(price) || price <= 0) {
        return std::nullopt;
    }

    const double rounded = std::round(price * 100.0);
    if (rounded < 1 || rounded >= static_cast<double>(std::numeric_limits<PriceTicks>::max())) {
        return std::nullopt;
    }

    const auto ticks = static_cast<PriceTicks>(rounded);
    // Accept whole-cent dollar inputs on the legacy API. Matching uses ticks only.
    if (static_cast<double>(ticks) / 100.0 != price) {
        return std::nullopt;
    }
    return ticks;
}

OrderId Order::get_id() const {
    return id;
}

double Order::get_price() const {
    return static_cast<double>(price) / 100.0;
}

PriceTicks Order::get_price_ticks() const {
    return price;
}

int Order::get_quantity() const {
    return this->quantity;
}

std::uint64_t Order::get_timestamp() const {
    return this->timestamp;
}

OrderType Order::get_type() const {
    return this->type;
}

void Order::set_quantity(int quantity) noexcept {
    this->quantity = std::max(0, quantity);
}
