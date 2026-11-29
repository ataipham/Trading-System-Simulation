# Trading Lab HTTP server

`main.cpp` connects the C++ matching library to the React page. Drogon handles HTTP, cookies and static files. JsonCpp reads request objects and constructs responses. The matching engine executes orders and supplies the receipts that the server converts to JSON. [Server source](main.cpp) · [Matching engine](../src/README.md) · [Frontend](../web/src/README.md)

## Startup and configuration

CMake creates `trading_lab_server` when configured with `TRADING_LAB_BUILD_SERVER=ON`. The executable binds to `127.0.0.1:8080` by default, serves `index.html` and assets from `web/dist`, and registers the four API routes below. Run it from the repository root to use that default directory. The first command-line argument can supply a different directory. `portFromEnvironment()` reads `PORT` and validates that it is an integer from 1 to 65535. The server limits request bodies to 4,096 bytes. [Build and run instructions](../README.md) · [Server startup](main.cpp)

## Session state

Each active session holds a `Simulation` with one `Book`, the IDs of the two seeded sellers, and a deque containing up to 50 recent fills. Drogon uses the `trading_lab_session` cookie to find the session, and `getSimulation()` retrieves its simulation object. The cookie uses `SameSite=Lax`. The book and fills live in process memory and expire after an hour of inactivity or when the server exits. Requests that reach the same session share its book. The server dispatches synchronous handlers on one event loop so mutations are applied in dispatch order. [Implementation](main.cpp)

Starting or resetting a simulation seeds ten shares at $99.01 and ten at $99.05, using the same fixture as the console demo. `resetSession()` prepares the fresh simulation and its response, then replaces the current session's stored simulation. That clears the old orders and fills and restarts the book's ID and event counters. The session cookie can keep identifying the same session after reset. [Shared seed](../examples/SweepScenario.h)

## HTTP API

Drogon passes a request pointer and a `Reply` callback to each handler. The handler reads the request, builds an HTTP response and calls `reply(response)` to send it. A JSON response starts as a `Json::Value` in C++ and travels as text in the HTTP response body. [Handler types](main.cpp)

| Method and path | Handler | Result |
| --- | --- | --- |
| `POST /api/session` | `startSession()` | Creates a simulation when needed and returns its snapshot. Repeating the call with the same active cookie returns the existing state. |
| `POST /api/session/reset` | `resetSession()` | Replaces the current simulation and returns a fresh seeded snapshot. |
| `GET /api/book` | `readBook()` | Returns the current snapshot for the session. |
| `POST /api/orders` | `submitOrder()` | Validates a limit order, submits it to the book, appends its fills to the tape and returns a receipt. |

Successful API calls return HTTP 200. Reset, snapshot reads and order submission require a started simulation and return HTTP 401 when one is missing. An invalid order returns HTTP 400. An order for a replaced simulation returns HTTP 409 before matching. `jsonResponse()` sets the status and `Cache-Control: no-store`. `errorResponse()` returns a JSON object with an `error` message. [HTTP handlers](main.cpp)

### Order input

Send a JSON object with `Content-Type: application/json` to `POST /api/orders`. Copy `simulationId` from the snapshot you used to prepare the order. On HTTP 409, read the current book and review the order against it before resubmitting.

```json
{
  "simulationId": "<simulationId from your snapshot>",
  "requestId": "demo-buy",
  "symbol": "NVDA",
  "side": "buy",
  "priceTicks": 10000,
  "quantity": 25
}
```

The server accepts `NVDA`, sides `buy` and `sell`, and a nonempty request ID up to 100 bytes. `priceTicks` and `quantity` must be positive JSON integers. The maximum price is the largest safe JavaScript integer, 9,007,199,254,740,991, and quantity must fit a signed C++ `int`. `isInteger()` checks the parsed JSON type before the numeric conversion. Each valid submission enters the matcher as a new order, including a submission with a repeated request ID. The ID is echoed for correlation with the response. [Validation and submission](main.cpp)

### Receipt and snapshot

`receiptJson()` serializes order ID, status, total shares filled and remaining, event sequence bounds, and all fills for the submission. `statusName()` maps the engine statuses to `resting`, `partiallyFilled`, and `filled`. `fillJson()` supplies the same five fields for a receipt's fills and the recent tape.

| JSON shape | Fields and order |
| --- | --- |
| Receipt | `simulationId`, `requestId`, `orderId`, `status`, `filledQuantity`, `remainingQuantity`, `acceptedSequence`, `finalSequence`, and `fills` in execution order. |
| Fill | `incomingOrderId`, `restingOrderId`, `priceTicks`, `quantity`, and `sequence`. Order IDs identify the two orders, and sequence identifies the match event within the current book. |
| Snapshot | `simulationId`, `symbol`, `bids`, `asks`, `openOrders`, and `recentFills` in chronological order. |
| Book level | `priceTicks` and the total `quantity` resting at that price. Bids are sorted high to low and asks low to high. |
| Open order | `orderId`, `side`, `priceTicks`, and remaining `quantity` for an individual visitor order. |

The server assigns a new `simulationId` when it creates or resets a simulation. Use the ID to identify which run a snapshot or receipt belongs to, since a fresh book starts its order IDs and event sequences from the beginning.

`snapshotJson()` queries the engine for both sides, then `depthJson()` combines adjacent orders at the same price. The two seeded orders count toward depth while they rest. Open orders list the visitor's remaining orders. `snapshotJson()` adds the recent tape independently of the open orders so a fill stays visible after its order leaves the book. [Response construction](main.cpp)

## Try the API in PowerShell

With the server running on port 8080, this example starts a fresh test session in PowerShell, places one buy, and resets that session. The `-SessionVariable` and `-WebSession` options carry the cookie between requests.

```powershell
$base = 'http://127.0.0.1:8080'
$snapshot = Invoke-RestMethod -Uri "$base/api/session" -Method Post -SessionVariable lab

$order = @{
    simulationId = $snapshot.simulationId
    requestId = 'demo-buy'
    symbol = 'NVDA'
    side = 'buy'
    priceTicks = 10000
    quantity = 25
} | ConvertTo-Json

Invoke-RestMethod -Uri "$base/api/orders" -Method Post -WebSession $lab -ContentType 'application/json' -Body $order
Invoke-RestMethod -Uri "$base/api/book" -WebSession $lab
Invoke-RestMethod -Uri "$base/api/session/reset" -Method Post -WebSession $lab
```

The buy returns two fills and five open shares under order #3. The first book read shows those fills and a bid at $100. The reset response shows the two original asks with empty open orders and an empty tape. [Example trade](../src/README.md#example-trade)
