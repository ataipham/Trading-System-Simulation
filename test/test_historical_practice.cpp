#include "HistoricalPracticeSession.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace trading_lab {
namespace {

using namespace std::chrono;
constexpr auto midnight = duration_cast<microseconds>(sys_days(2025y / January / 1).time_since_epoch()).count();
constexpr auto minuteUs = duration_cast<microseconds>(minutes(1)).count();
constexpr PracticeUnits quantity = 2'000'000; // 0.02 BTC
constexpr auto price = 65'002 * practiceScale;
constexpr auto closePrice = 65'100 * practiceScale;

HistoricalCandle candle(int minute, PracticeUnits open, PracticeUnits close, std::int64_t id,
                        std::int64_t offsetUs = 0) {
    return {minute, open, std::max(open, close), std::min(open, close), close, quantity,
            midnight + minute * minuteUs + offsetUs, id};
}

HistoricalDayData market(std::initializer_list<HistoricalCandle> candles) {
    return {{"2025-01-01", "fixture-version", "BTCUSDT", "fixture"}, candles};
}

TEST(HistoricalPracticeTest, BuysWithFeeInBtcAndMarksAtClose) {
    auto history = market({candle(604, price, closePrice, 101, 10'000'000)});
    PracticeRules rules;
    HistoricalPracticeSession session(history, rules);
    history.day.datasetVersion = "a later version";
    history.candles.clear();
    rules.feeBasisPoints = 50;

    EXPECT_EQ(session.day().utcDate, "2025-01-01");
    EXPECT_EQ(session.day().datasetVersion, "fixture-version");
    EXPECT_EQ(session.rules().version, "practice-v1");
    EXPECT_EQ(session.rules().feeBasisPoints, 10);
    EXPECT_EQ(session.clockMinute(), 0);
    EXPECT_EQ(session.balances(), (PracticeBalances{1'000'000'000'000, 0}));
    EXPECT_EQ(session.portfolioValue(), 1'000'000'000'000);
    EXPECT_FALSE(session.markPrice());
    EXPECT_TRUE(session.revealedCandles().empty());

    for (int hour = 0; hour < 10; ++hour) {
        session.advance(60);
    }
    for (int minute = 0; minute < 4; ++minute) {
        session.advance(1);
    }
    session.submitOrder(PracticeSide::Buy, quantity, "Breakout");
    ASSERT_NE(session.pendingOrder(), nullptr);
    EXPECT_EQ(session.pendingOrder()->submittedMinute, 604);
    EXPECT_EQ(session.pendingOrder()->note, "Breakout");
    EXPECT_EQ(session.pendingOrder()->balancesAtSubmission, (PracticeBalances{1'000'000'000'000, 0}));
    EXPECT_TRUE(session.revealedCandles().empty());
    session.advance(1);

    ASSERT_EQ(session.orders().size(), 1);
    EXPECT_EQ(session.orders().front().status, PracticeOrderStatus::Filled);
    ASSERT_TRUE(session.orders().front().fill);
    const auto& fill = *session.orders().front().fill;
    EXPECT_EQ(fill.quantity, 2'000'000);
    EXPECT_EQ(fill.price, price);
    EXPECT_EQ(fill.notional, 130'004'000'000);
    EXPECT_EQ(fill.fee, 2'000);
    EXPECT_EQ(fill.feeAsset, PracticeAsset::Btc);
    EXPECT_EQ(session.balances(), (PracticeBalances{869'996'000'000, 1'998'000}));
    EXPECT_EQ(session.portfolioValue(), 1'000'065'800'000);
    EXPECT_EQ(session.markPrice(), closePrice);
    EXPECT_EQ(session.revealedCandles().size(), 1);
    EXPECT_EQ(session.valuations().back().clockMinute, 605);
}

TEST(HistoricalPracticeTest, SellsWithFeeInUsdt) {
    constexpr auto sellPrice = 65'000 * practiceScale;
    HistoricalPracticeSession session(market({candle(0, price, price, 1), candle(1, sellPrice, sellPrice, 2)}));
    session.submitOrder(PracticeSide::Buy, quantity);
    session.advance(1);
    session.submitOrder(PracticeSide::Sell, 1'000'000); // 0.01 BTC
    session.advance(1);

    ASSERT_TRUE(session.orders().back().fill);
    const auto& fill = *session.orders().back().fill;
    EXPECT_EQ(fill.notional, 65'000'000'000);
    EXPECT_EQ(fill.fee, 65'000'000);
    EXPECT_EQ(fill.feeAsset, PracticeAsset::Usdt);
    EXPECT_EQ(session.balances(), (PracticeBalances{934'931'000'000, 998'000}));
}

TEST(HistoricalPracticeTest, RejectsAtFillPriceAndKeepsBalances) {
    constexpr auto lowPrice = 1 * practiceScale;
    HistoricalPracticeSession session(market({candle(0, price, price, 1), candle(1, price, price, 2),
                                              candle(2, lowPrice, price, 3)}));
    session.submitOrder(PracticeSide::Buy, practiceScale); // Costs more than the initial cash.
    session.advance(1);
    EXPECT_EQ(session.orders().back().status, PracticeOrderStatus::Rejected);
    EXPECT_EQ(session.orders().back().rejection, PracticeRejection::InsufficientUsdt);
    EXPECT_FALSE(session.orders().back().fill);
    EXPECT_EQ(session.balances(), PracticeBalances{});

    session.submitOrder(PracticeSide::Sell, quantity);
    session.advance(1);
    EXPECT_EQ(session.orders().back().rejection, PracticeRejection::InsufficientBtc);
    EXPECT_EQ(session.balances(), PracticeBalances{});

    session.submitOrder(PracticeSide::Buy, quantity); // Worth 0.02 USDT at the open.
    session.advance(1);
    EXPECT_EQ(session.orders().back().rejection, PracticeRejection::BelowMinimumNotional);
    EXPECT_EQ(session.balances(), PracticeBalances{});
    EXPECT_EQ(session.clockMinute(), 3);
    EXPECT_EQ(session.valuations().size(), 3);
}

TEST(HistoricalPracticeTest, UsesOnlyTheFirstTradeOfAnEligibleMinute) {
    // H1 folds two trades at minute 2's opening timestamp into one candle.
    // ID 4 sets the open and ID 5 sets the close, even if ID 5 arrives first in the ZIP.
    HistoricalPracticeSession session(market({candle(0, price, price, 3), candle(2, 103 * practiceScale,
                                                                               104 * practiceScale, 4)}));
    session.advance(1);
    session.submitOrder(PracticeSide::Buy, 10'000'000);
    session.advance(1);
    ASSERT_NE(session.pendingOrder(), nullptr);
    EXPECT_EQ(session.markPrice(), price);
    EXPECT_EQ(session.revealedCandles().size(), 1);
    EXPECT_EQ(session.balances(), PracticeBalances{});

    session.advance(1);
    ASSERT_TRUE(session.orders().front().fill);
    const auto& fill = *session.orders().front().fill;
    EXPECT_EQ(fill.minute, 2);
    EXPECT_EQ(fill.tradeTimeUs, midnight + 2 * minuteUs);
    EXPECT_EQ(fill.tradeId, 4);
    EXPECT_EQ(fill.price, 103 * practiceScale);
    EXPECT_EQ(session.markPrice(), 104 * practiceScale);
}

TEST(HistoricalPracticeTest, BatchAdvanceMatchesSixtySingleSteps) {
    HistoricalPracticeSession batch(market({candle(5, price, closePrice, 1), candle(47, price, price, 2),
                                            candle(60, price, price, 3)}));
    auto single = batch;
    batch.submitOrder(PracticeSide::Buy, quantity);
    single.submitOrder(PracticeSide::Buy, quantity);
    batch.advance(60);
    for (int minute = 0; minute < 60; ++minute) {
        single.advance(1);
    }
    EXPECT_EQ(batch.clockMinute(), single.clockMinute());
    EXPECT_EQ(batch.balances(), single.balances());
    EXPECT_TRUE(std::ranges::equal(batch.orders(), single.orders()));
    EXPECT_TRUE(std::ranges::equal(batch.valuations(), single.valuations()));
    ASSERT_EQ(batch.valuations().size(), 60);
    EXPECT_FALSE(batch.valuations()[4].markPrice);
    EXPECT_EQ(batch.valuations()[6].markPrice, closePrice);
    EXPECT_EQ(batch.revealedCandles().size(), 2);
}

TEST(HistoricalPracticeTest, ValidatesCommandsAndFinishesEarly) {
    HistoricalPracticeSession session(market({candle(5, price, price, 1)}));
    EXPECT_THROW(session.submitOrder(PracticeSide::Buy, 0), std::invalid_argument);
    EXPECT_THROW(session.submitOrder(PracticeSide::Buy, -quantity), std::invalid_argument);
    EXPECT_THROW(session.submitOrder(PracticeSide::Buy, quantity + 1), std::invalid_argument);
    EXPECT_THROW(session.advance(2), std::invalid_argument);
    EXPECT_EQ(session.clockMinute(), 0);
    EXPECT_TRUE(session.orders().empty());
    session.submitOrder(PracticeSide::Buy, quantity);
    EXPECT_THROW(session.submitOrder(PracticeSide::Sell, quantity), std::logic_error);
    session.advance(5);
    session.finish();
    session.finish();
    EXPECT_TRUE(session.finished());
    EXPECT_EQ(session.clockMinute(), 5);
    EXPECT_EQ(session.pendingOrder(), nullptr);
    EXPECT_EQ(session.orders().front().status, PracticeOrderStatus::Canceled);
    EXPECT_FALSE(session.orders().front().fill);
    EXPECT_TRUE(session.revealedCandles().empty());
    EXPECT_THROW(session.advance(1), std::logic_error);
    EXPECT_THROW(session.submitOrder(PracticeSide::Buy, quantity), std::logic_error);
}

TEST(HistoricalPracticeTest, ProcessesTheFinalMinutesThenClosesAtMidnight) {
    HistoricalPracticeSession fills(market({candle(1439, price, price, 1, minuteUs - 1)}));
    HistoricalPracticeSession cancels(market({candle(1437, price, price, 1)}));
    for (auto* session : {&fills, &cancels}) {
        for (int hour = 0; hour < 23; ++hour) {
            session->advance(60);
        }
        for (const int step : {15, 15, 15, 5, 5, 1, 1, 1}) {
            session->advance(step);
        }
        ASSERT_EQ(session->clockMinute(), 1438);
        session->submitOrder(PracticeSide::Buy, quantity);
        session->advance(60);
        EXPECT_EQ(session->clockMinute(), 1440);
        EXPECT_EQ(session->valuations().size(), 1440);
        EXPECT_TRUE(session->finished());
        EXPECT_EQ(session->pendingOrder(), nullptr);
    }
    ASSERT_TRUE(fills.orders().front().fill);
    EXPECT_EQ(fills.orders().front().fill->minute, 1439);
    EXPECT_EQ(cancels.orders().front().status, PracticeOrderStatus::Canceled);

    const auto nextDayAtMidnight = market({candle(1439, price, price, 1, minuteUs)});
    EXPECT_THROW(HistoricalPracticeSession{nextDayAtMidnight}, std::invalid_argument);
}

TEST(HistoricalPracticeTest, RejectsOrderWhenItsNotionalExceedsInt64) {
    constexpr PracticeUnits max = std::numeric_limits<PracticeUnits>::max();
    HistoricalPracticeSession orderOverflow(market({candle(0, price, price, 1)}));
    orderOverflow.submitOrder(PracticeSide::Buy, max - max % orderOverflow.rules().quantityStep);
    orderOverflow.advance(1);
    EXPECT_EQ(orderOverflow.orders().front().rejection, PracticeRejection::AmountOutOfRange);
    EXPECT_EQ(orderOverflow.balances(), PracticeBalances{});
}

TEST(HistoricalPracticeTest, ValuationOverflowRollsBackOnlyTheFailingAdvance) {
    constexpr auto max = std::numeric_limits<PracticeUnits>::max();
    HistoricalPracticeSession batch(market({candle(0, practiceScale, practiceScale, 1), candle(1, max, max, 2)}));
    batch.submitOrder(PracticeSide::Buy, 6 * practiceScale);
    auto single = batch;
    const auto submitted = batch.orders().front();

    EXPECT_THROW(batch.advance(60), std::overflow_error);
    EXPECT_EQ(batch.clockMinute(), 0);
    EXPECT_EQ(batch.balances(), PracticeBalances{});
    EXPECT_TRUE(batch.valuations().empty());
    EXPECT_TRUE(batch.revealedCandles().empty());
    ASSERT_NE(batch.pendingOrder(), nullptr);
    EXPECT_EQ(*batch.pendingOrder(), submitted);

    single.advance(1);
    ASSERT_EQ(single.orders().front().status, PracticeOrderStatus::Filled);
    ASSERT_EQ(single.valuations().size(), 1);
    const auto filled = single.orders().front();
    const auto valuation = single.valuations().front();
    EXPECT_THROW(single.advance(1), std::overflow_error);
    EXPECT_EQ(single.clockMinute(), 1);
    EXPECT_EQ(single.balances(), (PracticeBalances{9'994 * practiceScale, 599'400'000}));
    EXPECT_EQ(single.pendingOrder(), nullptr);
    ASSERT_EQ(single.orders().size(), 1);
    EXPECT_EQ(single.orders().front(), filled);
    ASSERT_EQ(single.valuations().size(), 1);
    EXPECT_EQ(single.valuations().front(), valuation);
    ASSERT_EQ(single.revealedCandles().size(), 1);
    EXPECT_EQ(single.revealedCandles().front().minute, 0);
}

TEST(HistoricalPracticeTest, RoundsAmountsDownToWholeUnits) {
    const PracticeRules rules{"rounding-fixture", 10, 1, 1};
    HistoricalPracticeSession session(market({candle(0, practiceScale + 1, practiceScale - 1, 1)}), rules);
    session.submitOrder(PracticeSide::Buy, 1'001);
    session.advance(1);

    ASSERT_TRUE(session.orders().front().fill);
    EXPECT_EQ(session.orders().front().fill->notional, 1'001);
    EXPECT_EQ(session.orders().front().fill->fee, 1);
    EXPECT_EQ(session.balances().btc, 1'000);
    EXPECT_EQ(session.portfolioValue(), 999'999'999'998);
}

}
}
