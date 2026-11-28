#include "examples/SweepScenario.h"

#include <iomanip>
#include <iostream>

int main() {
    Book book;
    const auto sellers = sweep_demo::seed(book);

    std::cout << "Simulated NVDA order book\n" << std::fixed << std::setprecision(2)
              << "Ask #" << sellers.first << ": " << sweep_demo::sharesPerAsk << " at $"
              << sweep_demo::firstAsk / 100.0 << '\n'
              << "Ask #" << sellers.second << ": " << sweep_demo::sharesPerAsk << " at $"
              << sweep_demo::secondAsk / 100.0 << '\n'
              << "Submitting buy for " << sweep_demo::buyQuantity << " at $"
              << sweep_demo::buyLimit / 100.0 << '\n';

    const auto receipt = book.submitLimitOrder(OrderType::Buy, sweep_demo::buyLimit, sweep_demo::buyQuantity);
    long double totalTicks = 0;
    for (const auto& fill : receipt.fills) {
        totalTicks += static_cast<long double>(fill.priceTicks) * fill.quantity;
        std::cout << "Fill " << fill.sequence << ": buy #" << fill.incomingOrderId << " matched sell #"
                  << fill.restingOrderId << " for " << fill.quantity << " at $" << fill.priceTicks / 100.0 << '\n';
    }

    std::cout << "Order #" << receipt.orderId << ": " << receipt.filledQuantity << " filled";
    if (receipt.filledQuantity > 0) {
        std::cout << " at an average of $" << totalTicks / receipt.filledQuantity / 100.0L;
    }
    std::cout << ", " << receipt.remainingQuantity << " remaining\n";

    const auto bids = book.getRestingOrdersAtTicks(OrderType::Buy, sweep_demo::buyLimit);
    if (!bids.empty()) {
        std::cout << "Resting bid #" << bids.front().get_id() << ": " << bids.front().get_quantity()
                  << " at $" << bids.front().get_price() << '\n';
    }
}
