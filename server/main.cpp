/** @file server/main.cpp
 *  @brief Drogon startup, session lifecycle, and JSON endpoints for Trading Lab.
 */
#include "TradingSession.h"

#include <drogon/drogon.h>
#include <drogon/utils/Utilities.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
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
using namespace trading_lab;
/** @brief Callback that sends an HTTP response to the client. */
using Reply = std::function<void(const HttpResponsePtr&)>;

constexpr char symbol[] = "NVDA";
constexpr char sessionKey[] = "nvdaSimulation";
constexpr char sessionCookie[] = "trading_lab_session";
constexpr char rateLimitKey[] = "apiRateLimit";
constexpr int maxOrderQuantity = 100'000;
constexpr int apiVersion = 1;
constexpr PriceTicks maxSafeJsonInteger = 9'007'199'254'740'991;

// The server uses one HTTP event loop. These counters belong to that loop.
struct ServerMetrics {
    std::uint64_t queueDepth = 0;
    std::uint64_t peakQueueDepth = 0;
    std::uint64_t commands = 0;
    std::uint64_t rejectedCommands = 0;
    std::uint64_t processingNs = 0;
    std::uint64_t maxProcessingNs = 0;
};

ServerMetrics metrics;
std::filesystem::path documentRoot;

struct RequestWindow {
    std::chrono::steady_clock::time_point started;
    unsigned count = 0;
};

/**
 * @brief Builds an API response with JSON content and caching disabled.
 * @param body JSON value to send.
 * @param status HTTP status to report. Defaults to 200.
 * @return Drogon response ready to pass to the reply callback.
 */
HttpResponsePtr jsonResponse(const Json::Value& body, drogon::HttpStatusCode status = drogon::k200OK) {
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(status);
    response->addHeader("Cache-Control", "no-store");
    return response;
}

/**
 * @brief Builds an API error response with a top-level error field.
 * @param status HTTP error status.
 * @param message Client-facing error text.
 * @param code Optional machine-readable reason.
 * @return JSON response with the given status and message.
 */
HttpResponsePtr errorResponse(drogon::HttpStatusCode status, const char* message, const char* code = nullptr) {
    Json::Value body(Json::objectValue);
    body["error"] = message;
    if (code) {
        body["code"] = code;
    }
    return jsonResponse(body, status);
}

HttpResponsePtr sessionRequired() {
    return errorResponse(drogon::k401Unauthorized,
                         "Your session is unavailable. Start a new simulation.",
                         "sessionRequired");
}

// Store the rate window on the browser session so resetting its book keeps the limit.
bool allowApiRequest(const HttpRequestPtr& request) {
    constexpr auto windowDuration = std::chrono::seconds(10);
    constexpr unsigned requestsPerWindow = 200;
    const auto now = std::chrono::steady_clock::now();
    bool allowed = false;
    request->session()->modify<RequestWindow>(rateLimitKey, [&](auto& window) {
        if (window.count == 0 || now - window.started >= windowDuration) {
            window = RequestWindow{now};
        }
        if (window.count < requestsPerWindow) {
            ++window.count;
            allowed = true;
        }
    });
    return allowed;
}

const char* sideName(OrderType side) {
    return side == OrderType::Buy ? "buy" : "sell";
}

const char* scenarioName(Scenario scenario) {
    return scenario == Scenario::Fifo ? "fifo" : "sweep";
}

Json::Value orderJson(OrderId id, OrderType side, PriceTicks price, int quantity) {
    Json::Value item(Json::objectValue);
    item["orderId"] = Json::UInt64(id);
    item["side"] = sideName(side);
    item["priceTicks"] = Json::Int64(price);
    item["quantity"] = quantity;
    return item;
}

Json::Value cancellationJson(const CancellationReceipt& cancellation) {
    Json::Value result(Json::objectValue);
    result["orderId"] = Json::UInt64(cancellation.orderId);
    result["cancelledQuantity"] = cancellation.cancelledQuantity;
    result["sequence"] = Json::UInt64(cancellation.sequence);
    return result;
}

/**
 * @brief Converts a match to the JSON shape used by receipts and the recent tape.
 * @param fill Executed match.
 * @return JSON object with both order IDs, the tick price, quantity, and event sequence.
 */
Json::Value fillJson(const Fill& fill) {
    Json::Value item(Json::objectValue);
    item["incomingOrderId"] = Json::UInt64(fill.incomingOrderId);
    item["restingOrderId"] = Json::UInt64(fill.restingOrderId);
    item["priceTicks"] = Json::Int64(fill.priceTicks);
    item["quantity"] = fill.quantity;
    item["sequence"] = Json::UInt64(fill.sequence);
    return item;
}

/**
 * @brief Maps an order status to its API string.
 * @param status Status from the matching engine.
 * @return The string resting, partiallyFilled, or filled.
 * @throws std::logic_error If the status is outside the defined enum values.
 */
const char* statusName(OrderStatus status) {
    switch (status) {
        case OrderStatus::Resting: return "resting";
        case OrderStatus::PartiallyFilled: return "partiallyFilled";
        case OrderStatus::Filled: return "filled";
    }
    throw std::logic_error("Unknown order status");
}

/**
 * @brief Converts one submission receipt to JSON and echoes the client request ID.
 * @param receipt Result from Book::submitLimitOrder().
 * @param requestId Client-supplied identifier for this request.
 * @param simulationId ID of the simulation that accepted the order.
 * @return JSON receipt with quantities, event sequence bounds, and ordered fills.
 */
Json::Value receiptJson(const ExecutionReceipt& receipt, const std::string& requestId,
                        const std::string& simulationId) {
    Json::Value result(Json::objectValue);
    result["simulationId"] = simulationId;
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

/**
 * @brief Aggregates resting quantities by price and collects the visitor's open orders.
 * @param orders One side of the book in price and arrival order.
 * @param market Identifies which orders belong to the visitor.
 * @param[in,out] openOrders Array to which individual visitor orders are appended.
 * @return JSON array of price levels in the same order as the input side.
 */
Json::Value depthJson(const std::vector<Order>& orders, const Market& market, Json::Value& openOrders) {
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
        if (market.isVisitorOrder(id)) {
            openOrders.append(orderJson(id, order.get_type(), ticks, order.get_quantity()));
        }
    }
    return depth;
}

/**
 * @brief Builds the current market and activity snapshot.
 * @param simulation Identifies the scenario and simulation.
 * @param market Book and activity to serialize, from live or replay.
 * @return Simulation ID, symbol, both sides of the book, individual open orders, and recent fills.
 */
Json::Value snapshotJson(const TradingSession& simulation, const Market& market) {
    Json::Value snapshot(Json::objectValue);
    snapshot["apiVersion"] = apiVersion;
    snapshot["simulationId"] = simulation.id;
    snapshot["symbol"] = symbol;
    snapshot["scenario"] = scenarioName(simulation.scenario);
    snapshot["scenarioVersion"] = simulation.version;
    snapshot["sequence"] = Json::UInt64(market.book().getLastSequence());
    snapshot["position"] = Json::Int64(market.position());
    snapshot["tradeCount"] = Json::UInt64(market.tradeCount());
    snapshot["openOrders"] = Json::Value(Json::arrayValue);
    snapshot["bids"] = depthJson(market.book().getRestingOrders(OrderType::Buy), market, snapshot["openOrders"]);
    snapshot["asks"] = depthJson(market.book().getRestingOrders(OrderType::Sell), market, snapshot["openOrders"]);
    snapshot["recentFills"] = Json::Value(Json::arrayValue);
    for (const auto& fill : market.recentFills()) {
        snapshot["recentFills"].append(fillJson(fill));
    }
    return snapshot;
}

/**
 * @brief Looks up the simulation associated with the request's Drogon session.
 * @param request Incoming request whose Drogon session is queried.
 * @return Session state, or an empty pointer for an uninitialized session.
 */
std::shared_ptr<TradingSession> getTradingSession(const HttpRequestPtr& request) {
    return request->session()->get<std::shared_ptr<TradingSession>>(sessionKey);
}

/**
 * @brief Handles POST /api/session by opening or resuming a simulation.
 * @param request Incoming request. Its Drogon session can be new or existing.
 * @param reply Receives HTTP 200 with the current snapshot.
 */
void startSession(const HttpRequestPtr& request, Reply&& reply) {
    auto simulation = getTradingSession(request);
    if (!simulation) {
        simulation = std::make_shared<TradingSession>(drogon::utils::getUuid(), Scenario::Sweep);
        request->session()->insert(sessionKey, simulation);
        // Replace an expired or client-supplied cookie before it gains a market.
        request->session()->changeSessionIdToClient();
    }
    reply(jsonResponse(snapshotJson(*simulation, simulation->market())));
}

/**
 * @brief Handles POST /api/session/reset by replacing the caller's simulation.
 *
 * Assigns a fresh simulation ID, restores the starting asks, and clears the fill tape.
 * @param request Incoming request, optionally with a scenario and reset preconditions.
 * @param reply Receives a fresh snapshot or an error if a precondition fails.
 */
void resetSession(const HttpRequestPtr& request, Reply&& reply) {
    const auto simulation = getTradingSession(request);
    if (!simulation) {
        reply(sessionRequired());
        return;
    }

    auto scenario = simulation->scenario;
    if (!request->body().empty()) {
        const auto body = request->getJsonObject();
        if (!body || !body->isObject() || ((*body)["scenario"] != "sweep" && (*body)["scenario"] != "fifo")) {
            reply(errorResponse(drogon::k400BadRequest, "Choose the sweep or fifo scenario."));
            return;
        }
        if (body->isMember("simulationId")) {
            const auto& expected = (*body)["simulationId"];
            if (!expected.isString() || expected.asString().empty()) {
                reply(errorResponse(drogon::k400BadRequest, "Provide the simulationId from your book snapshot."));
                return;
            }
            if (expected.asString() != simulation->id) {
                reply(errorResponse(drogon::k409Conflict, "The simulation changed. Review the updated book before resetting.",
                                    "simulationChanged"));
                return;
            }
        }
        if (body->isMember("onlyIfUnused")) {
            const auto& onlyIfUnused = (*body)["onlyIfUnused"];
            if (!onlyIfUnused.isBool()) {
                reply(errorResponse(drogon::k400BadRequest, "onlyIfUnused must be a boolean."));
                return;
            }
            if (onlyIfUnused.asBool() && !simulation->journal().empty()) {
                reply(errorResponse(drogon::k409Conflict, "Applying this scenario clears the current trading history.",
                                    "simulationHasActivity"));
                return;
            }
        }
        scenario = (*body)["scenario"] == "fifo" ? Scenario::Fifo : Scenario::Sweep;
    }

    // Prepare the new snapshot before replacing the session's current book.
    auto fresh = std::make_shared<TradingSession>(drogon::utils::getUuid(), scenario);
    auto response = jsonResponse(snapshotJson(*fresh, fresh->market()));
    request->session()->modify<std::shared_ptr<TradingSession>>(sessionKey, [&fresh](auto& current) {
        current = std::move(fresh);
    });
    reply(response);
}

/**
 * @brief Handles GET /api/book by reading the caller's order book and activity.
 * @param request Incoming request for the active session.
 * @param reply Receives HTTP 200 with the current snapshot, or 401 if no simulation exists.
 */
void readBook(const HttpRequestPtr& request, Reply&& reply) {
    if (const auto simulation = getTradingSession(request)) {
        reply(jsonResponse(snapshotJson(*simulation, simulation->market())));
    } else {
        reply(sessionRequired());
    }
}

/**
 * @brief Checks the parsed JSON type before converting a number to C++.
 * @param value JSON field to validate.
 * @return True for a signed or unsigned JSON integer.
 */
bool isInteger(const Json::Value& value) {
    return value.type() == Json::intValue || value.type() == Json::uintValue;
}

/** Validates, deduplicates, and executes an order submission or cancellation. */
void submitCommand(const HttpRequestPtr& request, const Reply& reply, bool cancellation) {
    const auto simulation = getTradingSession(request);
    if (!simulation) {
        reply(sessionRequired());
        return;
    }

    const auto body = request->getJsonObject();
    if (!body || !body->isObject()) {
        reply(errorResponse(drogon::k400BadRequest, "Send the command as a JSON object."));
        return;
    }
    const auto& simulationId = (*body)["simulationId"];
    const auto& requestId = (*body)["requestId"];
    if (!simulationId.isString() || simulationId.asString().empty()) {
        reply(errorResponse(drogon::k400BadRequest, "Provide the simulationId from your book snapshot."));
        return;
    }
    if (!requestId.isString() || requestId.asString().empty() || requestId.asString().size() > 100) {
        reply(errorResponse(drogon::k400BadRequest, "Provide a requestId of 1 to 100 characters."));
        return;
    }
    if (simulationId.asString() != simulation->id) {
        reply(errorResponse(drogon::k409Conflict,
                            "The simulation changed. Review the updated book before taking action again.",
                            "simulationChanged"));
        return;
    }

    Command command;
    if (cancellation) {
        const auto& id = (*body)["orderId"];
        if (!isInteger(id) || !id.isUInt64() || id.asUInt64() == 0) {
            reply(errorResponse(drogon::k400BadRequest, "Provide a positive order ID."));
            return;
        }
        command = Cancel{id.asUInt64()};
    } else {
        const auto& side = (*body)["side"];
        const auto& price = (*body)["priceTicks"];
        const auto& quantity = (*body)["quantity"];
        if ((*body)["symbol"] != symbol || (side != "buy" && side != "sell")) {
            reply(errorResponse(drogon::k400BadRequest, "Choose NVDA and a buy or sell side."));
            return;
        }
        if (!isInteger(price) || !price.isInt64() || price.asInt64() <= 0 || price.asInt64() > maxSafeJsonInteger) {
            reply(errorResponse(drogon::k400BadRequest, "Enter a positive whole number of cents."));
            return;
        }
        if (!isInteger(quantity) || !quantity.isInt() || quantity.asInt() <= 0 || quantity.asInt() > maxOrderQuantity) {
            reply(errorResponse(drogon::k400BadRequest, "Enter a whole number of shares from 1 to 100,000."));
            return;
        }
        command = Place{side == "buy" ? OrderType::Buy : OrderType::Sell, price.asInt64(), quantity.asInt()};
    }

    const auto key = requestId.asString();
    if (simulation->wouldExceedHistoryLimit(key)) {
        reply(errorResponse(drogon::k409Conflict, "This run reached its history limit. Reset the simulation to trade again.",
                            "historyLimit"));
        return;
    }
    const auto* receipt = simulation->execute(key, command);
    if (!receipt) {
        reply(errorResponse(drogon::k409Conflict, "This request ID was already used for a different command.",
                            "requestIdConflict"));
    } else if (const auto* execution = std::get_if<ExecutionReceipt>(receipt)) {
        reply(jsonResponse(receiptJson(*execution, key, simulation->id)));
    } else if (const auto& cancelled = std::get<std::optional<CancellationReceipt>>(*receipt)) {
        auto body = cancellationJson(*cancelled);
        body["requestId"] = key;
        body["simulationId"] = simulation->id;
        reply(jsonResponse(body));
    } else {
        reply(errorResponse(drogon::k404NotFound, "That order is not open in your session."));
    }
}

void submitOrder(const HttpRequestPtr& request, Reply&& reply) {
    submitCommand(request, reply, false);
}

void cancelOrder(const HttpRequestPtr& request, Reply&& reply) {
    submitCommand(request, reply, true);
}

/** Regenerates the timeline from a fresh engine and serves its requested prefix. */
void readReplay(const HttpRequestPtr& request, Reply&& reply) {
    const auto simulation = getTradingSession(request);
    if (!simulation) {
        reply(sessionRequired());
        return;
    }

    const auto& expected = request->getParameter("simulationId");
    if (!expected.empty() && expected != simulation->id) {
        reply(errorResponse(drogon::k409Conflict, "The simulation changed. Refresh the book to view its replay.",
                            "simulationChanged"));
        return;
    }

    Market replay(simulation->scenario);
    const auto first = replay.book().getLastSequence();
    const auto last = simulation->market().book().getLastSequence();
    auto through = last;
    const auto& limit = request->getParameter("through");
    if (!limit.empty()) {
        const auto end = limit.data() + limit.size();
        const auto [parsed, error] = std::from_chars(limit.data(), end, through);
        if (error != std::errc{} || parsed != end || through < first || through > last) {
            reply(errorResponse(drogon::k400BadRequest, "Choose a sequence within this replay."));
            return;
        }
    }

    Json::Value result(Json::objectValue);
    result["initialSnapshot"] = snapshotJson(*simulation, replay);
    result["initialOrders"] = Json::Value(Json::arrayValue);
    for (const auto side : {OrderType::Buy, OrderType::Sell}) {
        for (const auto& order : replay.book().getRestingOrders(side)) {
            result["initialOrders"].append(orderJson(order.get_id(), side, order.get_price_ticks(), order.get_quantity()));
        }
    }
    result["events"] = Json::Value(Json::arrayValue);
    result["finalSequence"] = Json::UInt64(last);
    auto append = [&result, through](EventSequence sequence, const char* type, const char* key, Json::Value value) {
        if (sequence <= through) {
            Json::Value event(Json::objectValue);
            event["sequence"] = Json::UInt64(sequence);
            event["type"] = type;
            event[key] = std::move(value);
            result["events"].append(std::move(event));
        }
    };
    for (const auto& command : simulation->journal()) {
        if (replay.book().getLastSequence() >= through) {
            break;
        }
        const auto receipt = replay.apply(command);
        if (const auto* order = std::get_if<Place>(&command)) {
            const auto& execution = std::get<ExecutionReceipt>(receipt);
            append(execution.acceptedSequence, "accepted", "order",
                   orderJson(execution.orderId, order->side, order->price, order->quantity));
            for (const auto& fill : execution.fills) {
                auto detail = fillJson(fill);
                detail["positionChange"] = replay.positionChange(order->side, fill);
                append(fill.sequence, "fill", "fill", std::move(detail));
            }
            if (execution.remainingQuantity > 0) {
                append(execution.finalSequence, "rested", "order",
                       orderJson(execution.orderId, order->side, order->price, execution.remainingQuantity));
            }
        } else {
            const auto& cancellation = std::get<std::optional<CancellationReceipt>>(receipt).value();
            append(cancellation.sequence, "cancelled", "cancellation", cancellationJson(cancellation));
        }
    }
    reply(jsonResponse(result));
}

/** Reports readiness of the packaged page and API. */
void health(const HttpRequestPtr&, Reply&& reply) {
    std::error_code error;
    const bool ready = std::filesystem::is_regular_file(documentRoot / "index.html", error);
    Json::Value body(Json::objectValue);
    body["status"] = ready ? "ok" : "assetsMissing";
    reply(jsonResponse(body, ready ? drogon::k200OK : drogon::k503ServiceUnavailable));
}

void readMetrics(const HttpRequestPtr&, Reply&& reply) {
    Json::Value body(Json::objectValue);
    body["queueDepth"] = Json::UInt64(metrics.queueDepth);
    body["peakQueueDepth"] = Json::UInt64(metrics.peakQueueDepth);
    body["commands"] = Json::UInt64(metrics.commands);
    body["rejectedCommands"] = Json::UInt64(metrics.rejectedCommands);
    body["totalCommandProcessingNs"] = Json::UInt64(metrics.processingNs);
    body["maxCommandProcessingNs"] = Json::UInt64(metrics.maxProcessingNs);
    body["streamGaps"] = Json::nullValue; // Snapshot mode has no event stream.
    reply(jsonResponse(body));
}

void recordCommand(const HttpRequestPtr& request, const HttpResponsePtr& response,
                   std::chrono::steady_clock::time_point start, std::uint64_t waitedNs) {
    const auto elapsed = std::chrono::steady_clock::now() - start;
    const auto processingNs = std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
    const auto status = response->statusCode();
    ++metrics.commands;
    if (status >= 400) ++metrics.rejectedCommands;
    metrics.processingNs += processingNs;
    metrics.maxProcessingNs = std::max(metrics.maxProcessingNs, static_cast<std::uint64_t>(processingNs));

    Json::Value event(Json::objectValue);
    event["path"] = request->path();
    event["status"] = static_cast<int>(status);
    event["queuedNs"] = Json::UInt64(waitedNs);
    event["processingNs"] = Json::UInt64(processingNs);
    if (const auto body = request->getJsonObject(); body && body->isObject()) {
        event["requestId"] = (*body)["requestId"];
        event["requestedSimulationId"] = (*body)["simulationId"];
    }
    if (const auto session = getTradingSession(request)) {
        event["simulationId"] = session->id;
        event["sequence"] = Json::UInt64(session->market().book().getLastSequence());
    }
    if (const auto body = response->getJsonObject(); body) {
        if (body->isMember("error")) event["error"] = (*body)["error"];
        if (body->isMember("orderId")) event["orderId"] = (*body)["orderId"];
        if (body->isMember("finalSequence")) event["receiptSequence"] = (*body)["finalSequence"];
        else if (body->isMember("sequence")) event["receiptSequence"] = (*body)["sequence"];
    }
    Json::StreamWriterBuilder writer;
    writer["indentation"] = "";
    std::clog << Json::writeString(writer, event) << '\n';
}

/** Queues reads and writes together so a read or reset cannot overtake a command. */
template <void (*Handler)(const HttpRequestPtr&, Reply&&), bool observeCommand = false>
void enqueue(const HttpRequestPtr& request, Reply&& reply) {
    const auto queued = std::chrono::steady_clock::now();
    ++metrics.queueDepth;
    metrics.peakQueueDepth = std::max(metrics.peakQueueDepth, metrics.queueDepth);
    drogon::app().getIOLoop(0)->queueInLoop([request, reply = std::move(reply), queued] {
        --metrics.queueDepth;
        const auto start = std::chrono::steady_clock::now();
        const auto waited = std::chrono::duration_cast<std::chrono::nanoseconds>(start - queued).count();
        Reply finish = [&](const HttpResponsePtr& response) {
            if constexpr (observeCommand) recordCommand(request, response, start, waited);
            reply(response);
        };
        try {
            const auto cookie = request->getCookie(sessionCookie);
            // Drogon briefly keeps the old ID mapped during a rotation.
            if (!cookie.empty() && cookie != request->session()->sessionId()) {
                finish(sessionRequired());
                return;
            }
            if (!allowApiRequest(request)) {
                auto response = errorResponse(drogon::k429TooManyRequests, "Too many requests. Try again in 10 seconds.",
                                              "rateLimited");
                response->addHeader("Retry-After", "10");
                finish(response);
                return;
            }
            Handler(request, Reply{finish});
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            finish(errorResponse(drogon::k500InternalServerError, "The simulator could not process the request."));
        }
    });
}

/**
 * @brief Reads the local listener port from the PORT environment variable.
 * @return Configured port, or 8080 when PORT is unset.
 * @throws std::invalid_argument If PORT falls outside 1 to 65535 or contains nonnumeric text.
 */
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

/**
 * @brief Registers the API, configures sessions and assets, and starts Drogon.
 * @param argc Number of command-line arguments.
 * @param argv Command-line arguments. The optional first argument sets the asset directory.
 * @return Zero after normal shutdown, or one if a standard exception escapes.
 */
int main(int argc, char** argv) {
    try {
        const auto port = portFromEnvironment();
        const auto* listen = std::getenv("TRADING_LAB_LISTEN_ADDRESS");
        const std::string address = listen ? listen : "127.0.0.1";
        const auto* secure = std::getenv("TRADING_LAB_SECURE_COOKIE");
        auto& app = drogon::app();
        if (secure && std::string_view(secure) == "1") {
            app.registerPreSendingAdvice([](const auto&, const HttpResponsePtr& response) {
                if (auto cookie = response->getCookie(sessionCookie)) {
                    cookie.setSecure(true);
                    response->addCookie(std::move(cookie));
                }
            });
        }
        documentRoot = argc > 1 ? argv[1] : "web/dist";
        app.registerHandler("/healthz", &health, {drogon::Get});
        app.registerHandler("/api/session", &enqueue<startSession>, {drogon::Post});
        app.registerHandler("/api/session/reset", &enqueue<resetSession>, {drogon::Post});
        app.registerHandler("/api/book", &enqueue<readBook>, {drogon::Get});
        app.registerHandler("/api/orders", &enqueue<submitOrder, true>, {drogon::Post});
        app.registerHandler("/api/orders/cancel", &enqueue<cancelOrder, true>, {drogon::Post});
        app.registerHandler("/api/replay", &enqueue<readReplay>, {drogon::Get});
        app.registerHandler("/api/metrics", &enqueue<readMetrics>, {drogon::Get});

        // Synchronous handlers on one event loop apply commands in dispatch order.
        app.setThreadNum(1)
            .enableSession(3600, drogon::Cookie::SameSite::kLax, sessionCookie)
            .setClientMaxBodySize(4096)
            .setDocumentRoot(documentRoot.string())
            .setHomePage("index.html")
            .addListener(address, port);
        std::cout << "Trading Lab listening at http://" << address << ':' << port << std::endl;
        app.run();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
