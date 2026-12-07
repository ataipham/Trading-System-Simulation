#ifndef TRADING_LAB_HISTORICAL_MARKET_STORE_H
#define TRADING_LAB_HISTORICAL_MARKET_STORE_H

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct sqlite3;

namespace trading_lab {

struct HistoricalDay {
    std::string utcDate;
    std::string datasetVersion; // SHA-256 of the source archive
    std::string symbol;
    std::string sourceUrl;
};

struct HistoricalCandle {
    int minute; // Minutes since midnight UTC
    // Prices and volume use integer units of 10^-8 USDT/BTC and 10^-8 BTC, respectively.
    std::int64_t openPrice; // Also the price of the first trade
    std::int64_t highPrice;
    std::int64_t lowPrice;
    std::int64_t closePrice;
    std::int64_t volume;
    std::int64_t firstTradeTimeUs; // Unix timestamp in microseconds
    std::int64_t firstTradeId;
};

struct HistoricalDayData {
    HistoricalDay day;
    // Chronological candles. An absent minute has no trades.
    std::vector<HistoricalCandle> candles;
};

class HistoricalMarketStore {
public:
    // Pin the current generation for this reader's lifetime, or open a standalone snapshot.
    explicit HistoricalMarketStore(const std::filesystem::path& snapshot);

    [[nodiscard]] std::vector<HistoricalDay> availableDays() const;
    [[nodiscard]] std::optional<std::string> latestDate() const;

    // With no explicit version, read the currently available version for this UTC date.
    [[nodiscard]] std::optional<HistoricalDayData> loadDay(
        std::string_view utcDate, std::optional<std::string_view> version = std::nullopt) const;

private:
    struct CloseDatabase {
        void operator()(sqlite3* database) const noexcept;
    };
    using Database = std::unique_ptr<sqlite3, CloseDatabase>;
    static Database openReadOnly(const std::filesystem::path& path);
    Database database_;
};

}

#endif
