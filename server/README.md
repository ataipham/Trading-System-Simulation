# Trading Lab HTTP server

`main.cpp` connects the C++ matching library to the React page. Drogon handles HTTP, cookies and static files. JsonCpp reads request objects and constructs responses. The matching engine executes orders and supplies the receipts that the server converts to JSON. [Server source](main.cpp) · [Matching engine](../src/README.md) · [Frontend](../web/src/README.md)

## Startup and configuration

CMake creates `trading_lab_server` when configured with `TRADING_LAB_BUILD_SERVER=ON`. The executable binds to `127.0.0.1:8080` by default, serves `index.html` and assets from `web/dist`, and registers the API routes below. Run it from the repository root to use that default directory. The first command-line argument can supply a different directory. `portFromEnvironment()` reads `PORT` and validates that it is an integer from 1 to 65535. The server limits request bodies to 4,096 bytes. [Build and run instructions](../README.md) · [Server startup](main.cpp)

The Docker image sets `TRADING_LAB_LISTEN_ADDRESS=0.0.0.0` and defaults to `PORT=10000`. When the service is behind an HTTPS proxy, set `TRADING_LAB_SECURE_COOKIE=1` to add the `Secure` flag to session cookies. The Render Blueprint sets this flag for the public service. [Dockerfile](../Dockerfile) · [Render configuration](../render.yaml)

## Session state

Each active browser session holds a `TradingSession` with a versioned scenario, a market, an ordered journal, and a receipt cache. The market tracks the book, the two seeded sellers, up to 50 recent fills, the total trade count, and the visitor's net position. Drogon finds the session using the `trading_lab_session` cookie with `HttpOnly` and `SameSite=Lax`. The server rotates the session ID when it creates a simulation for a browser without an active one. The state lives in process memory and expires after an hour of inactivity or when the server exits. A single event loop queues and dispatches both reads and writes in arrival order. [Session and market state](TradingSession.h)

The default `sweep` fixture seeds ten shares at $99.01 and ten at $99.05. The `fifo` fixture seeds both sellers at $99.01 in arrival order. Reset accepts an optional JSON body such as `{"scenario":"fifo"}`. An empty request keeps the active fixture. The browser sends `simulationId` to protect against stale resets and sets `onlyIfUnused` when changing the scenario automatically. A simulation with recorded commands returns `simulationHasActivity` for an automatic switch, so the browser can ask the visitor to apply the scenario. A successful reset replaces the simulation and its journal, changes its ID, and starts new engine counters. [Shared seed](../examples/SweepScenario.h)

## HTTP API

Drogon passes a request pointer and a `Reply` callback to each handler. The handler reads the request, builds an HTTP response and calls `reply(response)` to send it. A JSON response starts as a `Json::Value` in C++ and travels as text in the HTTP response body. [Handler types](main.cpp)

| Method and path | Handler | Result |
| --- | --- | --- |
| `POST /api/session` | `startSession()` | Creates a simulation when needed and returns its snapshot. Repeating the call with the same active cookie returns the existing state. |
| `POST /api/session/reset` | `resetSession()` | Replaces the current simulation and returns a fresh seeded snapshot. |
| `GET /api/book` | `readBook()` | Returns the current snapshot for the session. |
| `POST /api/orders` | `submitOrder()` | Validates a limit order, submits it to the book, appends its fills to the tape and returns a receipt. |
| `POST /api/orders/cancel` | `cancelOrder()` | Removes the open remainder of a visitor order by ID and returns a cancellation receipt. |
| `GET /api/replay` | `readReplay()` | Rebuilds the scenario in a fresh engine and returns its starting snapshot and ordered events. |
| `GET /healthz` | `health()` | Returns HTTP 200 when the server can serve the packaged entry page, or 503 when it is missing. |
| `GET /api/metrics` | `readMetrics()` | Reports waiting API requests, order and cancellation counts, rejections, and command processing time. |

Successful API calls return HTTP 200. Reset, snapshot reads and order submission require a started simulation and return HTTP 401 when one is missing. An invalid order returns HTTP 400. An order for a replaced simulation returns HTTP 409 before matching. `jsonResponse()` sets the status and `Cache-Control: no-store`. `errorResponse()` returns a JSON object with an `error` message. [HTTP handlers](main.cpp)

### Order input

Send a JSON object with `Content-Type: application/json` to `POST /api/orders`. Copy `simulationId` from the snapshot you used to prepare the order. If the server reports `simulationChanged`, read the current book and review the order against it before resubmitting.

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

The server accepts `NVDA`, sides `buy` and `sell`, and a nonempty request ID up to 100 bytes. `priceTicks` and `quantity` must be positive JSON integers. The maximum price is 9,007,199,254,740,991 ticks and the maximum quantity is 100,000 shares. A cancellation sends `simulationId`, `requestId`, and a positive integer `orderId`. It returns the cancelled quantity and its event sequence. A seeded, missing, or fully filled order returns HTTP 404. [Validation and submission](main.cpp)

Each run stores up to 128 request IDs for order and cancellation outcomes. At capacity, a new ID receives HTTP 409 with `historyLimit`. The session can still read replay and retry recorded IDs. Reset starts a fresh journal. Each browser session has a limit of 200 API requests per 10-second window, including across resets. HTTP 429 includes `Retry-After: 10`. [Request limits](main.cpp) · [Receipt cache](TradingSession.cpp)

Keep the request ID and command fields when retrying an order or cancellation. Within the same simulation, a matching retry returns the original outcome. Reusing the ID for different order fields or a different command type returns HTTP 409 with `code: "requestIdConflict"`. A replaced simulation returns HTTP 409 with `code: "simulationChanged"`. [Receipt cache](TradingSession.cpp)

### Receipt and snapshot

`receiptJson()` serializes order ID, status, total shares filled and remaining, event sequence bounds, and all fills for the submission. `statusName()` maps the engine statuses to `resting`, `partiallyFilled`, and `filled`. `fillJson()` supplies the same five fields for a receipt's fills and the recent tape.

| JSON shape | Fields and order |
| --- | --- |
| Receipt | `simulationId`, `requestId`, `orderId`, `status`, `filledQuantity`, `remainingQuantity`, `acceptedSequence`, `finalSequence`, and `fills` in execution order. |
| Cancellation | `simulationId`, `requestId`, `orderId`, `cancelledQuantity`, and `sequence`. |
| Fill | `incomingOrderId`, `restingOrderId`, `priceTicks`, `quantity`, and `sequence`. Order IDs identify the two orders, and sequence identifies the match event within the current book. |
| Snapshot | `apiVersion`, `simulationId`, `symbol`, `scenario`, `scenarioVersion`, `sequence`, `position`, `tradeCount`, `bids`, `asks`, `openOrders`, and `recentFills` in chronological order. |
| Book level | `priceTicks` and the total `quantity` resting at that price. Bids are sorted high to low and asks low to high. |
| Open order | `orderId`, `side`, `priceTicks`, and remaining `quantity` for an individual visitor order. |

The server assigns a new `simulationId` when it creates or resets a simulation. Use the ID to identify which run a snapshot or receipt belongs to, since a fresh book starts its order IDs and event sequences from the beginning.

`snapshotJson()` queries the engine for both sides, then `depthJson()` combines adjacent orders at the same price. The two seeded orders count toward depth while they rest. Open orders list the visitor's remaining orders. `snapshotJson()` adds the recent tape independently of the open orders so a fill stays visible after its order leaves the book. [Response construction](main.cpp)

## Replay

`GET /api/replay` returns `initialSnapshot`, `initialOrders`, `events`, and `finalSequence`. An optional `simulationId` checks the displayed simulation. The optional `through` includes events through that sequence, starting at the seed snapshot's sequence. In the default walkthrough, `through=6` ends after the first fill of order #3. Events are `accepted`, `fill`, `rested`, or `cancelled`. A fill carries its change to the visitor's net position. A match between two visitor orders contributes to trade count and adds zero net shares. [Replay handler](main.cpp)

## Health and command logs

Call `GET /healthz` to check the packaged app. `GET /api/metrics` reports the current and peak depth of the API request queue, the total number of order and cancellation requests and rejections, and their cumulative and maximum processing time in nanoseconds. `streamGaps` is null in snapshot mode. Metrics start at zero when the process starts.

The server writes one JSON line to stderr for every order or cancellation reply. To find a failed command, filter on the current `simulationId`, `sequence`, and HTTP `status` of 400 or higher. A rejected command leaves the engine sequence unchanged, so use `requestId` to distinguish multiple rejections at the same sequence. `requestedSimulationId` shows which run the browser sent, and `receiptSequence` shows the original receipt's event number when a retry reuses an earlier result. `queuedNs` measures time waiting for dispatch and `processingNs` measures handler time.

From the repository root, run the built server with the MSYS2 UCRT64 runtime on `PATH`. [Windows startup](../README.md#quick-start-on-windows)

```powershell
.\cmake-build-web\trading_lab_server.exe 2> trading-lab-server.log
# In a second window, look for a rejection around sequence 9.
Get-Content trading-lab-server.log | Where-Object {
    $_ -match '"sequence":9[,}]' -and $_ -match '"status":[45]\d{2}'
}
```

You can also launch the executable from the packaged directory after building it. [Package startup](../README.md#package-the-site-and-api)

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
