#include "HistoricalMarketStore.h"

#include <sqlite3.h>
#include <stdexcept>

namespace trading_lab {
namespace {

// Keep these in sync with tools/import_market_history.py.
constexpr int applicationId = 0x544C4853;
constexpr int schemaVersion = 1;

class Statement {
public:
    Statement(sqlite3* database, const char* sql) : database_(database) {
        sqlite3_stmt* raw = nullptr;
        const int result = sqlite3_prepare_v2(database_, sql, -1, &raw, nullptr);
        statement_.reset(raw);
        check(result);
    }

    void bindText(int index, std::string_view value) const {
        check(sqlite3_bind_text64(statement_.get(), index, value.empty() ? "" : value.data(),
                                  value.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
    }

    [[nodiscard]] bool next() const {
        const int result = sqlite3_step(statement_.get());
        if (result == SQLITE_DONE) {
            return false;
        }
        if (result != SQLITE_ROW) {
            throw std::runtime_error(sqlite3_errmsg(database_));
        }
        return true;
    }

    [[nodiscard]] std::string text(int column) const {
        const auto* value = sqlite3_column_text(statement_.get(), column);
        if (!value) {
            throw std::runtime_error("Missing text in history snapshot");
        }
        return {reinterpret_cast<const char*>(value),
                static_cast<std::size_t>(sqlite3_column_bytes(statement_.get(), column))};
    }

    [[nodiscard]] std::int64_t integer(int column) const {
        return sqlite3_column_int64(statement_.get(), column);
    }

private:
    void check(int result) const {
        if (result != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(database_));
        }
    }

    sqlite3* database_;
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement_{nullptr, &sqlite3_finalize};
};

HistoricalDay readDay(const Statement& row) {
    return {row.text(0), row.text(1), row.text(2), row.text(3)};
}

}

void HistoricalMarketStore::CloseDatabase::operator()(sqlite3* database) const noexcept {
    sqlite3_close(database);
}

HistoricalMarketStore::Database HistoricalMarketStore::openReadOnly(const std::filesystem::path& snapshot) {
    const auto path = snapshot.u8string();
    sqlite3* raw = nullptr;
    const int result = sqlite3_open_v2(reinterpret_cast<const char*>(path.c_str()), &raw,
                                       SQLITE_OPEN_READONLY, nullptr);
    Database database(raw);
    if (result != SQLITE_OK) {
        throw std::runtime_error(std::string("Cannot open history snapshot: ") +
                                 (raw ? sqlite3_errmsg(raw) : sqlite3_errstr(result)));
    }

    return database;
}

HistoricalMarketStore::HistoricalMarketStore(const std::filesystem::path& snapshot) {
    auto directory = snapshot;
    directory += ".snapshots";
    const auto manifest = directory / "current.sqlite";
    if (std::filesystem::exists(manifest)) {
        const auto catalog = openReadOnly(manifest);
        sqlite3_busy_timeout(catalog.get(), 5000);
        // Keep the SELECT active until the file is open. Publication and cleanup
        // can then retire this generation without racing a reader opening it.
        const Statement current(catalog.get(), "SELECT generation FROM current_snapshot");
        if (!current.next() || current.integer(0) <= 0) {
            throw std::runtime_error("Invalid history snapshot generation");
        }
        database_ = openReadOnly(directory / (std::to_string(current.integer(0)) + ".sqlite"));
    } else {
        database_ = openReadOnly(snapshot);
    }

    const Statement id(database_.get(), "PRAGMA application_id");
    const Statement version(database_.get(), "PRAGMA user_version");
    if (!id.next() || id.integer(0) != applicationId
        || !version.next() || version.integer(0) != schemaVersion) {
        throw std::runtime_error("Unsupported Trading Lab history snapshot format");
    }
}

std::vector<HistoricalDay> HistoricalMarketStore::availableDays() const {
    const Statement rows(database_.get(), R"sql(
        SELECT utc_date, dataset_version, symbol, source_url
        FROM recent_days JOIN dataset_versions USING (utc_date, dataset_version)
        ORDER BY utc_date
    )sql");
    std::vector<HistoricalDay> days;
    while (rows.next()) {
        days.push_back(readDay(rows));
    }
    return days;
}

std::optional<std::string> HistoricalMarketStore::latestDate() const {
    const Statement row(database_.get(), "SELECT utc_date FROM recent_days ORDER BY utc_date DESC LIMIT 1");
    if (!row.next()) {
        return std::nullopt;
    }
    return row.text(0);
}

std::optional<HistoricalDayData> HistoricalMarketStore::loadDay(
    std::string_view utcDate, std::optional<std::string_view> version) const {
    const Statement day(database_.get(), R"sql(
        SELECT utc_date, dataset_version, symbol, source_url
        FROM dataset_versions
        WHERE utc_date = ?1
          AND dataset_version = COALESCE(?2, (SELECT dataset_version FROM recent_days WHERE utc_date = ?1))
    )sql");
    day.bindText(1, utcDate);
    if (version) {
        day.bindText(2, *version);
    }
    if (!day.next()) {
        return std::nullopt;
    }

    HistoricalDayData market{readDay(day), {}};
    const Statement rows(database_.get(), R"sql(
        SELECT minute, open_price, high_price, low_price, close_price,
               volume, first_trade_time_us, first_trade_id
        FROM minute_candles
        WHERE utc_date = ?1 AND dataset_version = ?2
        ORDER BY minute
    )sql");
    rows.bindText(1, utcDate);
    rows.bindText(2, market.day.datasetVersion);
    while (rows.next()) {
        market.candles.push_back({
            static_cast<int>(rows.integer(0)), rows.integer(1), rows.integer(2), rows.integer(3),
            rows.integer(4), rows.integer(5), rows.integer(6), rows.integer(7)
        });
    }
    return market;
}

}
