# Trading Lab browser interface

The React page lets a visitor submit simulated NVDA limit orders, inspect fills, and reset their session. It renders the server's snapshots and receipts. The C++ book decides which orders match and at what price. [HTTP API](../../server/README.md) · [Matching rules](../../src/README.md)

## Files and entry point

| File | Responsibility |
| --- | --- |
| `main.tsx` | Mounts `TradingLab` in the root element. Owns page state, form actions, formatting, and the visible panels. |
| `api.ts` | Defines the frontend's TypeScript types for API responses and sends HTTP requests with `fetch`. |
| `pendingCommand.ts` | Stores one unconfirmed order or cancellation in the current tab across reloads. |
| `replay.ts` | Applies replay events to a display snapshot, including the current incoming order and next resting match. |
| `style.css` | Provides the theme, component styles, focus states, and responsive layout. |

`web/index.html` provides the root element. The production build bundles the frontend into `web/dist` for the C++ server to serve. In development, Vite serves the React app and forwards relative `/api` requests to the C++ server on port 8080. Keeping the requests relative lets the browser carry the session cookie in either mode. [HTML entry point](../index.html) · [Vite configuration](../vite.config.ts) · [Run instructions](../../README.md)

## API client and types

| Item | Use in the frontend |
| --- | --- |
| `Side` | Restricts the selection to `buy` or `sell`. |
| `Fill` | Holds both order IDs, price in cents, matched shares and event sequence. |
| `PriceLevel` | Holds a price in cents and the total shares at that level. |
| `OpenOrder` | Adds the individual order ID and side to the price and quantity fields. |
| `Snapshot` | Holds the symbol, bids, asks, open orders and recent fills. |
| `OrderReceipt` | Holds the request and order IDs, status, quantity totals, event bounds and fills for one submission. |
| `ApiError` | Adds the HTTP status to an error so the UI can distinguish a rejected order from an uncertain outcome. |

`request<T>()` calls `fetch`, reads error messages on unsuccessful responses and parses successful response bodies as JSON. The generic `T` tells TypeScript how callers expect to use the parsed value. Server-side validation protects incoming requests. [API client](api.ts)

| Client function | Request and use |
| --- | --- |
| `startSession()` | Sends `POST /api/session` on page load and when reconnecting. It opens or resumes the browser's simulation. |
| `readBook()` | Sends `GET /api/book` after a successful submission to refresh all tables. |
| `sendCommand(command)` | Sends a place or cancel command with the displayed simulation ID and a request ID. A retry uses the same command. |
| `readReplay(simulationId)` | Reads the timeline for the displayed simulation. |
| `resetSession(scenario, simulationId, onlyIfUnused)` | Requests a book seeded with the selected scenario. An automatic switch requires an unused book. |

## Page state and actions

`TradingLab` stores the latest server snapshot separately from local display state. Its form starts at **Buy, $100.00, 25 shares**. The latest receipt, selected fill, form fields and error message belong to the React page. Refreshing reloads those local values, then retrieves the book and tape from the server using the session cookie. `pending` marks a submission or reset in progress, so the page disables both actions during either request. [Page component](main.tsx)

1. **Connect.** `useEffect()` calls `connect()` on mount. A successful session request updates the snapshot and sets the status to Connected. Before the first snapshot, the order book shows Loading book or Book unavailable. A failure shows Disconnected and a Reconnect button.
2. **Submit or cancel.** Both use the displayed simulation ID and refresh the book after a receipt. Before sending, the browser saves the command and request ID in `sessionStorage`. If the outcome is uncertain, the Retry button resends them, including after reloading the same tab. The page clears the saved command when the outcome is known or the simulation changes.
3. **Switch or reset.** Selecting a scenario switches an unused book immediately. When the session has recorded commands, the browser shows **Apply scenario**, which starts a new run. A successful reset restores the form defaults and clears the previous receipt and fill selection.
4. **Replay.** The replay starts at the latest event. Previous and Next step through the timeline and display the remaining incoming quantity and next resting match. Trading controls are disabled until Return to live refreshes the current book.

The connection label reflects the latest handshake or request outcome. The page loads fresh data on connect, submit and reset. If the snapshot's simulation ID changes, the page clears the selected fill. The page also clears receipts for a different simulation once it has a fresh snapshot. [Action handlers](main.tsx)

## Formatting and visible panels

- **Prices.** `parsePrice()` accepts digits with up to two decimal places and uses `BigInt` arithmetic to combine dollars and cents. For example, `"99.05"` becomes `9905`. It returns a number once the result fits JavaScript's safe integer range. `dollars()` formats integer cents as currency, and `Intl.NumberFormat` adds grouping separators to dollar and share counts.
- **Quotes and depth.** The quote strip shows the best bid, spread, and best ask above the book. Bids and asks face each other, with depth bars scaled against the largest level on either side. Selecting an ask drafts a buy at that price. Selecting a bid drafts a sell. Both actions use the current share count and move focus to the ticket.
- **Order ticket and receipt.** The ticket calculates its limit value in cents before submission. The receipt shows the order ID, status, and the split between filled and open shares. When fills exist, it weights each price by shares traded, then rounds the average to the nearest cent.
- **Trade tape.** `TradeTape` renders the latest fill first. Selecting a fill reveals its incoming and resting order IDs directly below that row.
- **Open orders.** The table renders the visitor's resting orders from `snapshot.openOrders`, showing ID, side, limit price and remaining shares. [Rendering and formatting](main.tsx)

`style.css` defines shared colors and uses tabular figures for prices and quantities. The buy and sell controls use native radio inputs with CSS styling. Keyboard focus, error alerts and receipt updates have explicit styling or accessibility attributes. At 780 pixels the ticket stacks beneath the book. At 560 pixels the activity panels stack and the top bar can wrap. [Stylesheet](style.css)
