#include "TradingSession.h"

#include <utility>

namespace trading_lab {

Market::Market(Scenario scenario)
    : seedSellers_(sweep_demo::seed(book_, scenario == Scenario::Fifo ? sweep_demo::firstAsk : sweep_demo::secondAsk)) {
    recentFills_.reserve(tapeLimit);
}

bool Market::isVisitorOrder(OrderId id) const noexcept {
    return id != seedSellers_.first && id != seedSellers_.second;
}

int Market::positionChange(OrderType incomingSide, const Fill& fill) const noexcept {
    // Both sides of a match against another visitor order belong to the same visitor.
    if (isVisitorOrder(fill.restingOrderId)) {
        return 0;
    }
    return incomingSide == OrderType::Buy ? fill.quantity : -fill.quantity;
}

CommandReceipt Market::apply(const Command& command) {
    if (const auto* place = std::get_if<Place>(&command)) {
        auto receipt = book_.submitLimitOrder(place->side, place->price, place->quantity);
        for (const auto& fill : receipt.fills) {
            position_ += positionChange(place->side, fill);
            ++tradeCount_;
            if (recentFills_.size() == tapeLimit) {
                recentFills_.erase(recentFills_.begin());
            }
            recentFills_.push_back(fill);
        }
        return receipt;
    }

    const auto id = std::get<Cancel>(command).orderId;
    return isVisitorOrder(id) ? book_.cancelOrder(id) : std::nullopt;
}

TradingSession::TradingSession(std::string id, Scenario scenario)
    : id(std::move(id)), scenario(scenario), market_(scenario) {}

bool TradingSession::wouldExceedHistoryLimit(const std::string& requestId) const {
    constexpr std::size_t maxRecordedRequests = 128;
    return requests_.size() >= maxRecordedRequests && !requests_.contains(requestId);
}

const CommandReceipt* TradingSession::execute(const std::string& requestId, const Command& command) {
    const auto [entry, inserted] = requests_.try_emplace(requestId, ProcessedRequest{command, {}});
    if (!inserted) {
        return entry->second.command == command ? &entry->second.receipt : nullptr;
    }

    // Allocate the journal entry before mutating the engine. The tape and receipt storage
    // are ready by then, so a committed order always has a cached outcome.
    try {
        journal_.push_back(command);
        try {
            entry->second.receipt = market_.apply(command);
        } catch (...) {
            journal_.pop_back();
            throw;
        }
    } catch (...) {
        requests_.erase(entry);
        throw;
    }
    if (const auto* cancellation = std::get_if<std::optional<CancellationReceipt>>(&entry->second.receipt);
        cancellation && !*cancellation) {
        journal_.pop_back();
    }
    return &entry->second.receipt;
}

}
