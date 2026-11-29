#include <gtest/gtest.h>

#include "support/Workload.h"

namespace {
using namespace book_test;

struct Shares {
    int original = 0;
    int filled = 0;
    int cancelled = 0;
};

TEST(BookReferenceTest, SeededCommandsAndShareConservation) {
    for (const auto workload : {shallow, deep, cancelHeavy}) {
        for (const auto seed : {42u, 2026u, 104729u}) {
            auto commands = makeCommands(workload, seed, 2500);
            Book actual;
            ReferenceBook expected;
            std::vector<Shares> ledger(1); // ID zero is reserved.
            for (std::size_t index = 0; index < commands.size(); ++index) {
                SCOPED_TRACE(::testing::Message() << workload.name << " seed=" << seed << " command=" << index);
                const auto& command = commands[index];
                const auto result = apply(actual, command);
                ASSERT_TRUE(result == apply(expected, command));
                if (const auto* receipt = std::get_if<ExecutionReceipt>(&result)) {
                    ASSERT_EQ(receipt->orderId, ledger.size());
                    ledger.push_back({std::get<Place>(command).quantity});
                    for (const auto& fill : receipt->fills) {
                        ledger[fill.incomingOrderId].filled += fill.quantity;
                        ledger[fill.restingOrderId].filled += fill.quantity;
                    }
                } else if (const auto& cancelled = std::get<std::optional<CancellationReceipt>>(result)) {
                    ledger[cancelled->orderId].cancelled += cancelled->cancelledQuantity;
                }

                const auto resting = snapshot(actual);
                ASSERT_TRUE(resting == expected.snapshot());
                std::vector<int> open(ledger.size());
                for (const auto& order : resting) {
                    ASSERT_GT(order.quantity, 0);
                    ASSERT_LT(order.id, open.size());
                    ASSERT_EQ(open[order.id], 0);
                    open[order.id] = order.quantity;
                }
                for (std::size_t id = 1; id < ledger.size(); ++id) {
                    const auto& shares = ledger[id];
                    ASSERT_EQ(shares.original, shares.filled + open[id] + shares.cancelled) << "order=" << id;
                }
                const auto bestAsk = std::ranges::find(resting, OrderType::Sell, &RestingOrder::side);
                if (!resting.empty() && resting.front().side == OrderType::Buy && bestAsk != resting.end()) {
                    ASSERT_LT(resting.front().price, bestAsk->price);
                }
            }
        }
    }
}
}
