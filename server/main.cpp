#include "../examples/SweepScenario.h"

#include <drogon/drogon.h>

#include <charconv>
#include <cstdlib>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using drogon::HttpRequestPtr;
using drogon::HttpResponsePtr;
using Reply = std::function<void(const HttpResponsePtr&)>;

constexpr char symbol[] = "NVDA";
constexpr char sessionKey[] = "nvdaSimulation";
constexpr std::size_t tapeLimit = 50;
constexpr PriceTicks maxSafeJsonInteger = 9'007'199'254'740'991;

// Drogon stores one simulation for each active session.
struct Simulation {
    Book book;
    const sweep_demo::Sellers seedSellers = sweep_demo::seed(book);
    std::deque<Fill> recentFills;
};

HttpResponsePtr jsonResponse(const Json::Value& body, drogon::HttpStatusCode status = drogon::k200OK) {
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(status);
    response->addHeader("Cache-Control", "no-store");
    return response;
}

HttpResponsePtr errorResponse(drogon::HttpStatusCode status, const char* message) {
    Json::Value body(Json::objectValue);
    body["error"] = message;
    return jsonResponse(body, status);
}

Json::Value fillJson(const Fill& fill) {
    Json::Value item(Json::objectValue);
    item["incomingOrderId"] = Json::UInt64(fill.incomingOrderId);
    item["restingOrderId"] = Json::UInt64(fill.restingOrderId);
    item["priceTicks"] = Json::Int64(fill.priceTicks);
    item["quantity"] = fill.quantity;
    item["sequence"] = Json::UInt64(fill.sequence);
    return item;
}

const char* statusName(OrderStatus status) {
    switch (status) {
        case OrderStatus::Resting: return "resting";
        case OrderStatus::PartiallyFilled: return "partiallyFilled";
        case OrderStatus::Filled: return "filled";
    }
    throw std::logic_error("Unknown order status");
}

Json::Value receiptJson(const ExecutionReceipt& receipt, const std::string& requestId) {
    Json::Value result(Json::objectValue);
    result["requestId"] = requestId;
    result["orderId"] = Json::UInt64(receipt.orderId);
    result["status"] = statusName(receipt.status);
    result["filledQuantity"] = receipt.filledQuantity;
    result["remainingQuantity"] = receipt.remainingQuantity;
    result["acceptedSequence"] = Json::UInt64(receipt.acceptedSequence);
    result["finalSequence"] = Json::UInt64(receipt.finalSequence);
    result["fills"] = Json::Value(Json::arrayValue);
    for (const auto& fill : receipt.fills) {
        result["fills"].append(fillJson(fill));
    }
    return result;
}

Json::Value depthJson(const std::vector<Order>& orders, const Simulation& simulation,
                      const char* side, Json::Value& openOrders) {
    Json::Value depth(Json::arrayValue);
    // The book returns orders sorted by price, so equal prices are adjacent.
    for (const auto& order : orders) {
        const auto ticks = Json::Int64(order.get_price_ticks());
        if (depth.empty() || depth[depth.size() - 1]["priceTicks"].asInt64() != ticks) {
            Json::Value level(Json::objectValue);
            level["priceTicks"] = ticks;
            level["quantity"] = 0;
            depth.append(std::move(level));
        }
        auto& level = depth[depth.size() - 1];
        level["quantity"] = level["quantity"].asInt64() + order.get_quantity();

        // Seeded orders contribute to depth. Open orders lists the visitor's orders.
        const auto id = order.get_id();
        if (id != simulation.seedSellers.first && id != simulation.seedSellers.second) {
            Json::Value item(Json::objectValue);
            item["orderId"] = Json::UInt64(id);
            item["side"] = side;
            item["priceTicks"] = ticks;
            item["quantity"] = order.get_quantity();
            openOrders.append(std::move(item));
        }
    }
    return depth;
}

Json::Value snapshotJson(const Simulation& simulation) {
    Json::Value snapshot(Json::objectValue);
    snapshot["symbol"] = symbol;
    snapshot["openOrders"] = Json::Value(Json::arrayValue);
    snapshot["bids"] = depthJson(simulation.book.getRestingOrders(OrderType::Buy), simulation,
                                 "buy", snapshot["openOrders"]);
    snapshot["asks"] = depthJson(simulation.book.getRestingOrders(OrderType::Sell), simulation,
                                 "sell", snapshot["openOrders"]);
    snapshot["recentFills"] = Json::Value(Json::arrayValue);
    for (const auto& fill : simulation.recentFills) {
        snapshot["recentFills"].append(fillJson(fill));
    }
    return snapshot;
}

std::shared_ptr<Simulation> getSimulation(const HttpRequestPtr& request) {
    return request->session()->get<std::shared_ptr<Simulation>>(sessionKey);
}

void startSession(const HttpRequestPtr& request, Reply&& reply) {
    auto simulation = getSimulation(request);
    if (!simulation) {
        simulation = std::make_shared<Simulation>();
        request->session()->insert(sessionKey, simulation);
    }
    reply(jsonResponse(snapshotJson(*simulation)));
}

void resetSession(const HttpRequestPtr& request, Reply&& reply) {
    if (!getSimulation(request)) {
        reply(errorResponse(drogon::k401Unauthorized, "Start a simulation session first."));
        return;
    }

    // Prepare the new snapshot before replacing the session's current book.
    auto fresh = std::make_shared<Simulation>();
    auto response = jsonResponse(snapshotJson(*fresh));
    request->session()->modify<std::shared_ptr<Simulation>>(sessionKey, [&fresh](auto& current) {
        current = std::move(fresh);
    });
    reply(response);
}

void readBook(const HttpRequestPtr& request, Reply&& reply) {
    if (const auto simulation = getSimulation(request)) {
        reply(jsonResponse(snapshotJson(*simulation)));
    } else {
        reply(errorResponse(drogon::k401Unauthorized, "Start a simulation session first."));
    }
}

bool isInteger(const Json::Value& value) {
    // Check the parsed type before converting the number to C++.
    return value.type() == Json::intValue || value.type() == Json::uintValue;
}

void submitOrder(const HttpRequestPtr& request, Reply&& reply) {
    const auto simulation = getSimulation(request);
    if (!simulation) {
        reply(errorResponse(drogon::k401Unauthorized, "Start a simulation session first."));
        return;
    }

    const auto body = request->getJsonObject();
    if (!body || !body->isObject()) {
        reply(errorResponse(drogon::k400BadRequest, "Send the order as a JSON object."));
        return;
    }
    const auto& requestId = (*body)["requestId"];
    const auto& side = (*body)["side"];
    const auto& price = (*body)["priceTicks"];
    const auto& quantity = (*body)["quantity"];
    if (!requestId.isString() || requestId.asString().empty() || requestId.asString().size() > 100) {
        reply(errorResponse(drogon::k400BadRequest, "Provide a requestId of 1 to 100 characters."));
        return;
    }
    if ((*body)["symbol"] != symbol || (side != "buy" && side != "sell")) {
        reply(errorResponse(drogon::k400BadRequest, "Choose NVDA and a buy or sell side."));
        return;
    }
    if (!isInteger(price) || !price.isInt64() || price.asInt64() <= 0 || price.asInt64() > maxSafeJsonInteger) {
        reply(errorResponse(drogon::k400BadRequest, "Enter a positive whole number of cents."));
        return;
    }
    if (!isInteger(quantity) || !quantity.isInt() || quantity.asInt() <= 0) {
        reply(errorResponse(drogon::k400BadRequest, "Enter a positive whole number of shares."));
        return;
    }

    const auto type = side == "buy" ? OrderType::Buy : OrderType::Sell;
    const auto receipt = simulation->book.submitLimitOrder(type, price.asInt64(), quantity.asInt());
    for (const auto& fill : receipt.fills) {
        simulation->recentFills.push_back(fill);
        if (simulation->recentFills.size() > tapeLimit) {
            simulation->recentFills.pop_front();
        }
    }
    reply(jsonResponse(receiptJson(receipt, requestId.asString())));
}

unsigned short portFromEnvironment() {
    const char* value = std::getenv("PORT");
    if (value == nullptr) {
        return 8080;
    }
    const std::string_view text(value);
    unsigned short port = 0;
    const auto end = text.data() + text.size();
    const auto [parsed, error] = std::from_chars(text.data(), end, port);
    if (error != std::errc{} || parsed != end || port == 0) {
        throw std::invalid_argument("PORT must be an integer from 1 to 65535");
    }
    return port;
}
}

int main(int argc, char** argv) {
    try {
        const auto port = portFromEnvironment();
        auto& app = drogon::app();
        app.registerHandler("/api/session", &startSession, {drogon::Post});
        app.registerHandler("/api/session/reset", &resetSession, {drogon::Post});
        app.registerHandler("/api/book", &readBook, {drogon::Get});
        app.registerHandler("/api/orders", &submitOrder, {drogon::Post});

        // Synchronous handlers on one event loop apply commands in dispatch order.
        app.setThreadNum(1)
            .enableSession(3600, drogon::Cookie::SameSite::kLax, "trading_lab_session")
            .setClientMaxBodySize(4096)
            .setDocumentRoot(argc > 1 ? argv[1] : "web/dist")
            .setHomePage("index.html")
            .addListener("127.0.0.1", port);
        std::cout << "Trading Lab listening at http://127.0.0.1:" << port << std::endl;
        app.run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
