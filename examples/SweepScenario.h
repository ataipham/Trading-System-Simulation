#ifndef TRADING_LAB_SWEEP_SCENARIO_H
#define TRADING_LAB_SWEEP_SCENARIO_H

#include "Book.h"

namespace sweep_demo {
inline constexpr PriceTicks firstAsk = 9'901;
inline constexpr PriceTicks secondAsk = 9'905;
inline constexpr PriceTicks buyLimit = 10'000;
inline constexpr int sharesPerAsk = 10;
inline constexpr int buyQuantity = 25;

struct Sellers {
    OrderId first;
    OrderId second;
};

inline Sellers seed(Book& book, PriceTicks secondAskPrice = secondAsk) {
    const auto first = book.submitLimitOrder(OrderType::Sell, firstAsk, sharesPerAsk);
    const auto second = book.submitLimitOrder(OrderType::Sell, secondAskPrice, sharesPerAsk);
    return {first.orderId, second.orderId};
}
}

#endif
