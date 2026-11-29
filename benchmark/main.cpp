#include "MapBook.h"
#include "../test/support/Workload.h"

#include <charconv>
#include <chrono>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string_view>

namespace {
using namespace book_test;
using Clock = std::chrono::steady_clock;

std::uint64_t checksum(const Result& result) {
    if (const auto* receipt = std::get_if<ExecutionReceipt>(&result)) {
        return receipt->finalSequence + receipt->fills.size();
    }
    const auto& cancelled = std::get<std::optional<CancellationReceipt>>(result);
    return cancelled ? cancelled->sequence : 0;
}

template <typename Engine>
Engine seed(std::span<const Command> commands) {
    Engine engine;
    for (const auto& command : commands) apply(engine, command);
    return engine;
}

void verify(std::span<const Command> commands) {
    Book vector;
    MapBook map;
    for (std::size_t index = 0; index < commands.size(); ++index) {
        if (apply(vector, commands[index]) != apply(map, commands[index]) || snapshot(vector) != map.snapshot()) {
            throw std::runtime_error("Container results diverged at command " + std::to_string(index));
        }
    }
}

double percentile(std::vector<double>& data, unsigned percent) {
    const auto index = (data.size() * percent + 99) / 100 - 1;
    std::nth_element(data.begin(), data.begin() + index, data.end());
    return data[index];
}

template <typename Engine>
void measure(const char* name, std::span<const Command> all, std::size_t prefix, unsigned trials) {
    const auto initial = all.first(prefix);
    const auto commands = all.subspan(prefix);
    const auto placements = std::ranges::count_if(commands, [](const auto& c) { return std::holds_alternative<Place>(c); });
    std::uint64_t totalChecksum = 0;
    std::vector<double> rates, orderRates, medians, tails;
    for (unsigned trial = 0; trial <= trials; ++trial) {
        auto bulk = seed<Engine>(initial);
        const auto start = Clock::now();
        for (const auto& command : commands) totalChecksum += checksum(apply(bulk, command));
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        if (trial == 0) continue; // Full warm-up pass before collecting measurements.
        rates.push_back(commands.size() / seconds);
        orderRates.push_back(placements / seconds);

        auto sampled = seed<Engine>(initial);
        std::vector<double> durations;
        durations.reserve(commands.size());
        for (const auto& command : commands) {
            const auto before = Clock::now();
            const auto result = apply(sampled, command);
            durations.push_back(std::chrono::duration<double, std::nano>(Clock::now() - before).count());
            totalChecksum += checksum(result);
        }
        medians.push_back(percentile(durations, 50));
        tails.push_back(percentile(durations, 99));
    }
    std::cout << name << " commands/s=" << percentile(rates, 50)
              << " orders/s=" << percentile(orderRates, 50)
              << " p50_ns=" << percentile(medians, 50) << " p99_ns=" << percentile(tails, 50)
              << " checksum=" << totalChecksum << '\n';
}

unsigned positive(std::string_view argument) {
    unsigned value = 0;
    const auto end = argument.data() + argument.size();
    const auto result = std::from_chars(argument.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || value == 0) {
        throw std::invalid_argument("Use positive integers for commands and trials");
    }
    return value;
}
}

int main(int argc, char** argv) {
    try {
        const unsigned count = argc > 1 ? positive(argv[1]) : 6000;
        const unsigned trials = argc > 2 ? positive(argv[2]) : 5;
        constexpr unsigned workloadSeed = 104729;
        std::cout << "seed=" << workloadSeed << " commands=" << count << " trials=" << trials << '\n';
        for (const auto workload : {shallow, deep, cancelHeavy}) {
            const auto commands = makeCommands(workload, workloadSeed, count);
            verify(commands);
            const auto prefix = 2 * workload.levelsPerSide;
            const auto cancels = std::ranges::count_if(commands, [](const auto& c) { return std::holds_alternative<Cancel>(c); });
            std::cout << workload.name << " seeded_levels_per_side=" << workload.levelsPerSide
                      << " submissions=" << count - cancels << " cancellations=" << cancels << '\n';
            measure<Book>("  vector + ID index", commands, prefix, trials);
            measure<MapBook>("  ordered map      ", commands, prefix, trials);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
