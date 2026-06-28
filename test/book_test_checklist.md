# Book.cpp Test Checklist

## Category: No Matching (Resting Orders)

1. [x] **TestNoMatchingManual**
   - **Input**: Place Buy/Sell orders using manual parameters (`OrderType`, `price`, `quantity`).
   - **Expected Output**: Quantities remain unchanged; orders rest on the book.
2. [x] **TestNoMatching**
   - **Input**: Place Buy/Sell orders using `Order` objects.
   - **Expected Output**: Quantities remain unchanged; orders rest on the book.

## Category: Partial Fills (Price & Time Priority)

3. [x] **TestBidPartialFillsDifferentPrice**
   - **Input**: Resting Asks at `99.01` and `99.05`. Incoming Buy (Bid) at `99.01`.
   - **Expected Output**: Buy order matches with the best Ask (`99.01`). Buy quantity becomes `0`, Ask quantity is reduced.
4. [x] **TestAskPartialFillsDifferentPrice**
   - **Input**: Resting Bids at `99.05` and `99.01`. Incoming Sell (Ask) at `99.05`.
   - **Expected Output**: Sell order matches with the best Bid (`99.05`). Sell quantity becomes `0`, Bid quantity is reduced.
5. [x] **TestBidPartialFillsSamePrice**
   - **Input**: Two resting Asks at `99.05`. Incoming Buy (Bid) at `99.05` for a quantity larger than the first Ask but smaller than total.
   - **Expected Output**: First Ask is fully filled, second Ask is partially filled. Buy order is fully filled (`0`). Demonstrates FIFO time priority.
6. [ ] **TestAskPartialFillsSamePrice**
   - **Input**: Two resting Bids at `99.05`. Incoming Sell (Ask) at `99.05` for a quantity larger than the first Bid but smaller than total.
   - **Expected Output**: First Bid is fully filled, second Bid is partially filled. Sell order is fully filled (`0`). Demonstrates FIFO time priority for Bids.

## Category: Full Fills & Sweeping

7. [x] **TestBidFullFillsSamePrice**
   - **Input**: Resting Asks at `99.05`. Incoming Buy (Bid) fully consumes one Ask and partially consumes the next.
   - **Expected Output**: Buy order is fully filled. Remaining Asks are updated correctly.
8. [ ] **TestAskFullFillsSamePrice**
   - **Input**: Resting Bids at `99.05`. Incoming Sell (Ask) fully consumes one Bid and partially consumes the next.
   - **Expected Output**: Sell order is fully filled. Remaining Bids are updated correctly.
9. [ ] **TestBidSweepsAsks**
   - **Input**: Resting Asks at `99.01` and `99.05`. Aggressive incoming Buy (Bid) at `100.00` with large quantity.
   - **Expected Output**: Buy order fully consumes the `99.01` Ask, then consumes the `99.05` Ask. 
10. [x] **TestAskSweepsBids**
    - **Input**: Resting Bids at `99.05` and `99.01`. Aggressive incoming Sell (Ask) at `90.00` with large quantity.
    - **Expected Output**: Sell order fully consumes the `99.05` Bid, then partially/fully consumes the `99.01` Bid.

## Category: Edge Cases & Queries

11. [ ] **TestGetRestingOrdersNonExistentPrice**
    - **Input**: Call `getRestingOrdersAtPrice` for a price that has no orders.
    - **Expected Output**: Returns an empty queue.
12. [ ] **TestDisplayOrderAtPrice**
    - **Input**: Call `displayOrderAtPrice` for both existing and non-existing prices.
    - **Expected Output**: Correct standard output (may require capturing `std::cout` in the test).
