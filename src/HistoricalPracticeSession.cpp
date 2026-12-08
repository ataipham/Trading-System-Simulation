#include "HistoricalPracticeSession.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <expected>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace trading_lab {
namespace {

using Wide = __int128;
constexpr auto maxAmount = std::numeric_limits<PracticeUnits>::max();
constexpr int basisPointsPerUnit = 10'000;
constexpr int minutesPerDay = 24 * 60;
constexpr int maxAdvance = 60;
constexpr std::int64_t microsecondsPerMinute = 60'000'000;

Wide multiplyDivide(PracticeUnits amount, PracticeUnits multiplier, PracticeUnits divisor) {
    return static_cast<Wide>(amount) * multiplier / divisor;
}

struct Execution {
    PracticeBalances balances;
    PracticeFill fill;
};

std::expected<Execution, PracticeRejection> executeOrder(
    const PracticeOrder& order, const HistoricalCandle& candle, PracticeBalances balances,
    const PracticeRules& rules) {
    const Wide value = multiplyDivide(order.quantity, candle.openPrice, practiceScale);
    if (value > maxAmount) {
        return std::unexpected(PracticeRejection::AmountOutOfRange);
    }
    const auto notional = static_cast<PracticeUnits>(value);
    if (notional < rules.minimumNotional) {
        return std::unexpected(PracticeRejection::BelowMinimumNotional);
    }

    const bool isBuy = order.side == PracticeSide::Buy;
    if (isBuy && notional > balances.usdt) {
        return std::unexpected(PracticeRejection::InsufficientUsdt);
    }
    if (!isBuy && order.quantity > balances.btc) {
        return std::unexpected(PracticeRejection::InsufficientBtc);
    }

    const PracticeUnits received = isBuy ? order.quantity : notional;
    // With a fee below 100%, the result is bounded by the received amount.
    const auto fee = static_cast<PracticeUnits>(multiplyDivide(received, rules.feeBasisPoints, basisPointsPerUnit));
    PracticeUnits& credited = isBuy ? balances.btc : balances.usdt;
    PracticeUnits& debited = isBuy ? balances.usdt : balances.btc;
    const PracticeUnits net = received - fee;
    if (net > maxAmount - credited) {
        return std::unexpected(PracticeRejection::AmountOutOfRange);
    }
    credited += net;
    debited -= isBuy ? notional : order.quantity;
    return Execution{
        balances, {order.quantity, candle.openPrice, notional, fee, isBuy ? PracticeAsset::Btc : PracticeAsset::Usdt,
                   candle.minute, candle.firstTradeTimeUs, candle.firstTradeId}
    };
}

PracticeUnits portfolioValueAt(PracticeBalances balances, std::optional<PracticeUnits> mark) {
    const Wide value = balances.usdt + multiplyDivide(balances.btc, mark.value_or(0), practiceScale);
    if (value > maxAmount) {
        throw std::overflow_error("Historical practice portfolio value exceeds int64_t");
    }
    return static_cast<PracticeUnits>(value);
}

unsigned datePart(std::string_view part) {
    unsigned result;
    const auto [end, error] = std::from_chars(part.data(), part.data() + part.size(), result);
    if (error != std::errc{} || end != part.data() + part.size()) {
        throw std::invalid_argument("Historical practice date must be YYYY-MM-DD");
    }
    return result;
}

void validateMarket(const HistoricalDayData& market) {
    const std::string_view date = market.day.utcDate;
    if (market.day.symbol != "BTCUSDT" || market.day.datasetVersion.empty()) {
        throw std::invalid_argument("Historical practice requires a versioned BTCUSDT dataset");
    }
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        throw std::invalid_argument("Historical practice date must be YYYY-MM-DD");
    }
    using namespace std::chrono;
    const auto day = year(static_cast<int>(datePart(date.substr(0, 4))))
                     / datePart(date.substr(5, 2)) / datePart(date.substr(8, 2));
    if (!day.ok()) {
        throw std::invalid_argument("Invalid historical practice UTC date");
    }
    const auto midnight = duration_cast<microseconds>(sys_days(day).time_since_epoch()).count();
    int previousMinute = -1;
    for (const auto& candle : market.candles) {
        if (candle.minute <= previousMinute || candle.minute >= minutesPerDay
            || candle.openPrice <= 0 || candle.closePrice <= 0) {
            throw std::invalid_argument("Historical practice requires ordered, valid minute candles");
        }
        const auto start = midnight + candle.minute * microsecondsPerMinute;
        if (candle.firstTradeTimeUs < start || candle.firstTradeTimeUs >= start + microsecondsPerMinute) {
            throw std::invalid_argument("First trade falls outside the candle's UTC minute");
        }
        previousMinute = candle.minute;
    }
}

}

HistoricalPracticeSession::HistoricalPracticeSession(HistoricalDayData market, PracticeRules rules)
    : market_(std::move(market)), rules_(std::move(rules)) {
    if (rules_.version.empty() || rules_.quantityStep <= 0 || rules_.minimumNotional <= 0
        || rules_.feeBasisPoints < 0 || rules_.feeBasisPoints >= basisPointsPerUnit) {
        throw std::invalid_argument("Invalid historical practice rules");
    }
    validateMarket(market_);
}

PracticeUnits HistoricalPracticeSession::portfolioValue() const {
    return valuations_.empty() ? balances_.usdt : valuations_.back().portfolioValue;
}

std::optional<PracticeUnits> HistoricalPracticeSession::markPrice() const {
    return valuations_.empty() ? std::nullopt : valuations_.back().markPrice;
}

const PracticeOrder* HistoricalPracticeSession::pendingOrder() const {
    if (orders_.empty() || orders_.back().status != PracticeOrderStatus::Pending) {
        return nullptr;
    }
    return &orders_.back();
}

std::span<const HistoricalCandle> HistoricalPracticeSession::revealedCandles() const {
    return std::span<const HistoricalCandle>(market_.candles).first(revealedCount_);
}

void HistoricalPracticeSession::submitOrder(
    PracticeSide side, PracticeUnits quantity, std::optional<std::string> note) {
    if (finished_ || pendingOrder()) {
        throw std::logic_error("Cannot submit an order to a finished session or while an order is pending");
    }
    if ((side != PracticeSide::Buy && side != PracticeSide::Sell)
        || quantity <= 0 || quantity % rules_.quantityStep != 0) {
        throw std::invalid_argument("Invalid market order side or BTC quantity increment");
    }
    orders_.push_back({side, quantity, std::move(note), clockMinute_, balances_,
                       PracticeOrderStatus::Pending, std::nullopt, std::nullopt});
}

void HistoricalPracticeSession::advance(int minutes) {
    if (finished_) {
        throw std::logic_error("Cannot advance a finished historical practice session");
    }
    if (minutes != 1 && minutes != 5 && minutes != 15 && minutes != maxAdvance) {
        throw std::invalid_argument("Advance must be 1, 5, 15 or 60 minutes");
    }

    const int end = std::min(clockMinute_ + minutes, minutesPerDay);
    auto account = balances_;
    auto mark = markPrice();
    auto revealed = revealedCount_;
    const auto* order = pendingOrder();
    std::optional<std::expected<Execution, PracticeRejection>> execution;
    // Prepare the whole step before updating the session in case a valuation overflows.
    std::array<PracticeValuation, maxAdvance> points;
    for (int minute = clockMinute_; minute < end; ++minute) {
        if (revealed < market_.candles.size() && market_.candles[revealed].minute == minute) {
            const auto& candle = market_.candles[revealed++];
            if (order && !execution) {
                execution = executeOrder(*order, candle, account, rules_);
                if (*execution) {
                    account = (*execution)->balances;
                }
            }
            mark = candle.closePrice;
        }
        points[minute - clockMinute_] = {minute + 1, mark, portfolioValueAt(account, mark)};
    }

    valuations_.insert(valuations_.end(), points.begin(), points.begin() + (end - clockMinute_));
    balances_ = account;
    revealedCount_ = revealed;
    clockMinute_ = end;
    if (execution) {
        auto& completed = orders_.back();
        if (*execution) {
            completed.status = PracticeOrderStatus::Filled;
            completed.fill = (*execution)->fill;
        } else {
            completed.status = PracticeOrderStatus::Rejected;
            completed.rejection = execution->error();
        }
    }
    if (clockMinute_ == minutesPerDay) {
        finish();
    }
}

void HistoricalPracticeSession::finish() noexcept {
    if (pendingOrder()) {
        orders_.back().status = PracticeOrderStatus::Canceled;
    }
    finished_ = true;
}

}
