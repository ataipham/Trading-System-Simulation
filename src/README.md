# C++ matching engine

The engine matches limit orders for one instrument. `Book` holds buy and sell orders, matches them in price and arrival order, and returns an `ExecutionReceipt` for each submission. The caller chooses which instrument a book represents. The console demo and HTTP server share this library. [Console demo](../main.cpp) · [Server](../server/README.md) · [CMake targets](../CMakeLists.txt)

## Order data and units

| Type or member | Meaning |
| --- | --- |
| `PriceTicks` | A signed 64-bit integer. One tick is one US cent, so `9905` represents $99.05. |
| `OrderId` | An unsigned 64-bit ID assigned by the book. A newly constructed draft has ID `0`. |
| `OrderType` | The side of the order, either `Buy` or `Sell`. |
| `Order::price` and `Order::quantity` | The limit price in ticks and the number of shares still available to match. |
| `Order::timestamp` | The construction time in microseconds since the system clock epoch. Matching priority comes from submission order. |

The public `Order(type, price, quantity)` constructor accepts dollars as a `double`. It delegates to a private constructor marked with the empty `InTicks` tag. `Book`, declared as a friend, can call that constructor directly when it receives a price in ticks and can assign the private ID on acceptance. Construction rejects a nonpositive price, a negative quantity, or an invalid side. A draft can hold zero shares. Submitting it requires a positive quantity. [Order declarations](Order.h) · [Constructor and price conversion](Order.cpp)

`ticksFromDollars()` converts a finite positive dollar value to its nearest candidate tick, then checks that converting the tick back yields the input value. Invalid and out-of-range values produce an empty `std::optional`. The constructor uses that outcome to reject the price. For example, $99.05 is accepted and $99.055 is rejected. [Conversion code](Order.cpp)

| Order function | Behavior |
| --- | --- |
| `get_id()` | Returns the assigned ID or `0` for a draft. |
| `get_price()` | Converts the stored ticks to dollars for display or the dollar-based interface. |
| `get_price_ticks()` | Returns the integer price used to sort and match orders. |
| `get_quantity()` | Returns the number of shares currently on the object. |
| `get_type()` | Returns the order side. |
| `get_timestamp()` | Returns the object's construction time. |
| `set_quantity(quantity)` | Updates the share count and clamps a negative value to zero. This setter is `noexcept`. |

## How the book stores orders

`Book` holds a vector of bid levels sorted from highest to lowest price and a vector of ask levels sorted from lowest to highest. The first level on either side has the best available price. Each private `PriceLevel` has a tick price and a list of orders at that price. A new resting order goes to the back of its list. A match consumes from the front, which gives earlier submissions priority at the same price. [Book data members](Book.h)

`findPriceLevel()` uses `std::lower_bound` with the sort order of the selected side. The returned position is used both to look up an exact price and to insert a new level in the correct place. `addRestingOrder()` appends to an existing level or inserts a level at that position. Inserting or removing a vector level can move other levels. [Book implementation](Book.cpp)

## Submitting and reading orders

| Book function | Behavior |
| --- | --- |
| `submitLimitOrder(type, price, quantity)` | Takes integer ticks, constructs an order and returns its receipt. A deleted overload catches floating-point price arguments at compile time. |
| `placeOrder(type, price, quantity)` | Takes dollars and updates the `int& quantity` argument with the unfilled remainder after a successful submission. |
| `placeOrder(order)` | Runs the common matcher. It writes the accepted order ID and remainder into the supplied `Order&` and returns its receipt. |
| `cancelOrder(id)` | Removes a resting order's remaining shares and returns a cancellation receipt with its event sequence. The other orders at that price keep their arrival order. If nothing was removed, it returns `std::nullopt` and leaves the event sequence unchanged. |
| `getLastSequence()` | Reads the latest book event sequence, starting at zero before any commands. |
| `getRestingOrdersAtPrice(type, price)` | Looks up one side at a dollar price. Invalid prices and absent levels yield an empty queue. |
| `getRestingOrdersAtTicks(type, price)` | Returns a queue containing copies of the orders at one exact tick price and side. |
| `getRestingOrders(type)` | Returns a vector of copies for the entire side, in price and arrival order. The server uses this to assemble snapshots. |
| `displayOrderAtPrice(price)` | Checks both sides at a dollar price and prints order IDs, quantities and timestamps to the console. |

The book keeps its own copy of any resting remainder. Use a fresh query to observe later matches against it. A caller's `Order` object and previously returned receipts describe their state at the time of the call. [Public interface](Book.h) · [Queries](Book.cpp)

## How matching updates the book

1. `placeOrder(Order&)` checks the quantity and selects asks for an incoming buy or bids for an incoming sell. It starts a receipt using the next available order ID and event number.
2. The first pass walks eligible levels in priority order and records each `Fill`. A buy can match asks at or below its limit. A sell can match bids at or above its limit. The fill price is the resting order's price and the fill quantity is the smaller of the two remaining quantities.
3. If the incoming order has shares left, the book adds its remainder at the original limit and under the newly assigned ID. The routine builds the receipt and allocates this remainder before consuming orders on the opposite side.
4. The second pass applies the recorded fills, removing exhausted orders and reducing partially filled ones in place. It removes empty price levels from the front of the opposite vector.
5. The function updates the caller's order and advances the book's counters. Callers serialize writes to a book. The HTTP server does that on its single request event loop.

Order IDs and event sequences each start at `1` in a fresh book. An order keeps one ID through all its fills and any resting remainder. The `EventSequence` counter advances for acceptance, each fill, and the event that puts a remainder in the book. [Counters and receipt types](Book.h)

The `ExecutionReceipt` contains the incoming ID, totals filled and remaining, the acceptance and final event sequence, and fills in execution order. A `Fill` identifies the incoming and resting orders plus the executed price, quantity and event sequence. `Resting` means all requested shares went into the book, `PartiallyFilled` means some executed and the remainder is open, and `Filled` means all requested shares executed. The defaulted equality operators let tests compare receipts and fills field by field.

## Example trade

The shared scenario starts a fresh book with ten shares offered at $99.01 and ten at $99.05. Submit a buy for 25 shares at 10,000 ticks ($100.00). [Scenario](../examples/SweepScenario.h)

| Event sequence | Result |
| --- | --- |
| 5 | Buy order #3 is accepted. The two seed orders each used an acceptance and a resting event. |
| 6 | The buy fills ten shares against sell #1 at $99.01. |
| 7 | The buy fills ten shares against sell #2 at $99.05. |
| 8 | The remaining five shares rest as bid #3 at $100.00. |

The receipt has status `PartiallyFilled`, `filledQuantity = 20`, and `remainingQuantity = 5`. The volume-weighted average is $99.03. [Matching tests](../test/test_book.cpp)
