#include "HistoricalMarketStore.h"

#include <exception>
#include <iostream>

namespace {

void printDay(const trading_lab::HistoricalDay& day) {
    std::cout << day.utcDate << '\t' << day.datasetVersion << '\t'
              << day.symbol << '\t' << day.sourceUrl << '\n';
}

}

int main(int argc, char* argv[]) {
    if (argc < 2 || argc > 4) {
        std::cerr << "Usage: history_inspect SNAPSHOT [UTC_DATE [DATASET_VERSION]]\n";
        return 2;
    }
    try {
        const trading_lab::HistoricalMarketStore store(argv[1]);
        if (argc == 2) {
            std::cout << "Latest UTC date: " << store.latestDate().value_or("(none)") << '\n';
            for (const auto& day : store.availableDays()) {
                printDay(day);
            }
            return 0;
        }

        const auto day = argc == 4 ? store.loadDay(argv[2], argv[3]) : store.loadDay(argv[2]);
        if (!day) {
            std::cerr << "Requested date or dataset version is unavailable\n";
            return 1;
        }
        printDay(day->day);
        std::cout << "minute\topen_price\thigh_price\tlow_price\tclose_price\tvolume"
                     "\tfirst_trade_time_us\tfirst_trade_id\n";
        for (const auto& candle : day->candles) {
            std::cout << candle.minute << '\t' << candle.openPrice << '\t'
                      << candle.highPrice << '\t' << candle.lowPrice << '\t'
                      << candle.closePrice << '\t' << candle.volume << '\t'
                      << candle.firstTradeTimeUs << '\t' << candle.firstTradeId << '\n';
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
