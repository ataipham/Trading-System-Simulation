#ifndef TRADING_LAB_TRADING_SESSION_H
#define TRADING_LAB_TRADING_SESSION_H

#include "../examples/SweepScenario.h"

#include <string>
#include <unordered_map>
#include <variant>

namespace trading_lab {

enum class Scenario { Sweep, Fifo };

inline constexpr int scenarioVersion = 1;
inline constexpr std::size_t tapeLimit = 50;

struct Place {
    OrderType side;
    PriceTicks price;
    int quantity;
    bool operator==(const Place&) const = default;
};

struct Cancel {
    OrderId orderId;
    bool operator==(const Cancel&) const = default;
};

using Command = std::variant<Place, Cancel>;
using CommandReceipt = std::variant<ExecutionReceipt, std::optional<CancellationReceipt>>;

/** State rebuilt from the same fixture and commands for live trading and replay. */
class Market {
public:
    explicit Market(Scenario scenario);
    [[nodiscard]] CommandReceipt apply(const Command& command);
    [[nodiscard]] bool isVisitorOrder(OrderId id) const noexcept;
    [[nodiscard]] int positionChange(OrderType incomingSide, const Fill& fill) const noexcept;

    [[nodiscard]] const Book& book() const noexcept { return book_; }
    [[nodiscard]] const std::vector<Fill>& recentFills() const noexcept { return recentFills_; }
    [[nodiscard]] std::uint64_t tradeCount() const noexcept { return tradeCount_; }
    [[nodiscard]] std::int64_t position() const noexcept { return position_; }

private:
    Book book_;
    sweep_demo::Sellers seedSellers_;
    std::vector<Fill> recentFills_;
    std::uint64_t tradeCount_ = 0;
    std::int64_t position_ = 0;
};

/** A session's active scenario, ordered successful commands, and receipts for retries. */
class TradingSession {
public:
    TradingSession(std::string id, Scenario scenario);

    /** Returns an original or new receipt. A null pointer means the request ID was reused. */
    [[nodiscard]] const CommandReceipt* execute(const std::string& requestId, const Command& command);
    /** Returns whether a new request ID would exceed the replay and receipt storage limit. */
    [[nodiscard]] bool wouldExceedHistoryLimit(const std::string& requestId) const;
    [[nodiscard]] const Market& market() const noexcept { return market_; }
    [[nodiscard]] const std::vector<Command>& journal() const noexcept { return journal_; }

    const std::string id;
    const Scenario scenario;
    const int version = scenarioVersion;

private:
    struct ProcessedRequest {
        Command command;
        CommandReceipt receipt;
    };

    Market market_;
    std::vector<Command> journal_;
    std::unordered_map<std::string, ProcessedRequest> requests_;
};

}

#endif
