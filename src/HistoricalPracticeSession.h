#ifndef TRADING_LAB_HISTORICAL_PRACTICE_SESSION_H
#define TRADING_LAB_HISTORICAL_PRACTICE_SESSION_H

#include "HistoricalMarketStore.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace trading_lab {

/** BTC and USDT amounts and USDT/BTC prices in integer units of 10^-8. */
using PracticeUnits = std::int64_t;
inline constexpr PracticeUnits practiceScale = 100'000'000;

/** Rules copied into a session when it starts. Fees are in basis points. */
struct PracticeRules {
    std::string version = "practice-v1";
    int feeBasisPoints = 10;
    PracticeUnits quantityStep = 1'000;
    PracticeUnits minimumNotional = 5 * practiceScale;
};

struct PracticeBalances {
    PracticeUnits usdt = 10'000 * practiceScale;
    PracticeUnits btc = 0;
    bool operator==(const PracticeBalances&) const = default;
};

enum class PracticeSide { Buy, Sell };
enum class PracticeAsset { Btc, Usdt };
enum class PracticeOrderStatus { Pending, Filled, Rejected, Canceled };
enum class PracticeRejection { BelowMinimumNotional, InsufficientUsdt, InsufficientBtc, AmountOutOfRange };

struct PracticeFill {
    PracticeUnits quantity;
    PracticeUnits price;
    PracticeUnits notional;
    PracticeUnits fee;
    PracticeAsset feeAsset;
    int minute; ///< UTC minute index of the historical trade.
    std::int64_t tradeTimeUs;
    std::int64_t tradeId;
    bool operator==(const PracticeFill&) const = default;
};

struct PracticeOrder {
    PracticeSide side;
    PracticeUnits quantity;
    std::optional<std::string> note;
    int submittedMinute; ///< UTC minute index when the order was placed.
    PracticeBalances balancesAtSubmission;
    PracticeOrderStatus status = PracticeOrderStatus::Pending;
    std::optional<PracticeFill> fill;
    std::optional<PracticeRejection> rejection;
    bool operator==(const PracticeOrder&) const = default;
};

struct PracticeValuation {
    int clockMinute; ///< Clock after processing the preceding minute.
    std::optional<PracticeUnits> markPrice;
    PracticeUnits portfolioValue;
    bool operator==(const PracticeValuation&) const = default;
};

/** A single BTC/USDT practice day. The caller owns and serializes commands to the session. */
class HistoricalPracticeSession {
public:
    /** Takes ownership of one day from the market store and fixes its data and rules. */
    explicit HistoricalPracticeSession(HistoricalDayData market, PracticeRules rules = {});

    [[nodiscard]] const HistoricalDay& day() const { return market_.day; }
    [[nodiscard]] const PracticeRules& rules() const { return rules_; }
    [[nodiscard]] int clockMinute() const { return clockMinute_; }
    [[nodiscard]] bool finished() const { return finished_; }
    [[nodiscard]] PracticeBalances balances() const { return balances_; }
    [[nodiscard]] PracticeUnits portfolioValue() const;
    [[nodiscard]] std::optional<PracticeUnits> markPrice() const;

    /** The views are valid until the next command. Orders are in submission order. */
    [[nodiscard]] std::span<const PracticeOrder> orders() const { return orders_; }
    [[nodiscard]] const PracticeOrder* pendingOrder() const;
    [[nodiscard]] std::span<const PracticeValuation> valuations() const { return valuations_; }
    [[nodiscard]] std::span<const HistoricalCandle> revealedCandles() const;

    /** Queues one market order. Quantity is validated here, funds and value at the fill price. */
    void submitOrder(PracticeSide side, PracticeUnits quantity, std::optional<std::string> note = std::nullopt);

    /** Processes elapsed minutes in order up to midnight and commits them together.
     *  @throws std::overflow_error If any portfolio valuation exceeds int64_t.
     *  On valuation overflow the session retains its state from the start of this call.
     */
    void advance(int minutes);

    /** Closes the session at the current clock and cancels any pending order. */
    void finish() noexcept;

private:
    HistoricalDayData market_;
    PracticeRules rules_;
    PracticeBalances balances_;
    int clockMinute_ = 0;
    std::size_t revealedCount_ = 0;
    bool finished_ = false;
    std::vector<PracticeOrder> orders_;
    std::vector<PracticeValuation> valuations_;
};

}

#endif
