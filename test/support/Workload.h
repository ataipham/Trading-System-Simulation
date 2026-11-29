#pragma once

#include "ReferenceBook.h"

#include <random>

namespace book_test {

struct Workload {
    const char* name;
    unsigned levelsPerSide;
    unsigned cancelPercent;
    unsigned aggressivePercent;
};

inline constexpr Workload shallow{"shallow", 8, 15, 35};
inline constexpr Workload deep{"deep", 512, 15, 8};
inline constexpr Workload cancelHeavy{"cancel-heavy", 128, 45, 8};

inline std::vector<Command> makeCommands(Workload workload, unsigned seed, std::size_t count) {
    constexpr PriceTicks midpoint = 10'000;
    std::mt19937 random(seed);
    ReferenceBook generator;
    std::vector<Command> commands;
    commands.reserve(count + 2 * workload.levelsPerSide);
    auto append = [&](const Command& command) {
        commands.push_back(command);
        apply(generator, command);
    };

    for (unsigned distance = 1; distance <= workload.levelsPerSide; ++distance) {
        append(Place{OrderType::Buy, midpoint - distance, 100});
        append(Place{OrderType::Sell, midpoint + distance, 100});
    }

    for (std::size_t index = 0; index < count; ++index) {
        const auto& open = generator.byArrival();
        if (random() % 100 < workload.cancelPercent) {
            // Include unsuccessful cancellations as well as removals at every queue position.
            const auto id = open.empty() || random() % 10 == 0 ? OrderId{0} : open[random() % open.size()].id;
            append(Cancel{id});
            continue;
        }

        const auto side = random() % 2 == 0 ? OrderType::Buy : OrderType::Sell;
        const auto distance = PriceTicks{1} + random() % workload.levelsPerSide;
        const auto direction = side == OrderType::Buy ? -1 : 1;
        const bool aggressive = random() % 100 < workload.aggressivePercent;
        const auto price = midpoint + (aggressive ? -direction : direction) * static_cast<PriceTicks>(distance);
        append(Place{side, price, 1 + static_cast<int>(random() % 150)});
    }
    return commands;
}

}
