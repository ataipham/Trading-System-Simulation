# Order.cpp Test Checklist

## Category: Initialization

1. [x] **TestInitialization**
   - **Input**: `OrderType::Buy`, `150.5` (price), `100` (quantity)
   - **Expected Output**: Order is created successfully. Getters return `150.5`, `100`, and `Buy`.

2. [x] **TestInitializationSellOrder**
   - **Input**: `OrderType::Sell`, `50.0` (price), `200` (quantity)
   - **Expected Output**: Order is created successfully. Getters return `50.0`, `200`, and `Sell`.

3. [x] **TestZeroQuantityInitialization**
   - **Input**: `OrderType::Buy`, `150.5` (price), `0` (quantity)
   - **Expected Output**: Order is created successfully without throwing an exception (assuming 0 quantity is allowed initially).

## Category: Accessors & State (Getters/Setters)

4. [x] **TestGetOrderType**
   - **Input**: Order initialized with `OrderType::Buy`
   - **Expected Output**: `get_type()` returns `OrderType::Buy`

5. [x] **TestGetPrice**
   - **Input**: Order initialized with price `150.5`
   - **Expected Output**: `get_price()` returns `150.5`

6. [x] **TestGetQuantity**
   - **Input**: Order initialized with quantity `100`
   - **Expected Output**: `get_quantity()` returns `100`

7. [x] **TestSetQuantity**
   - **Input**: Order initialized with quantity `100`, call `set_quantity(200)`
   - **Expected Output**: `get_quantity()` returns `200`

8. [x] **TestSetQuantityZero**
    - **Input**: Order initialized with quantity `100`, call `set_quantity(0)`
    - **Expected Output**: `get_quantity()` returns `0`

9. [x] **TestSetQuantityNegative**
    - **Input**: Order initialized with quantity `100`, call `set_quantity(-10)`
    - **Expected Output**: Quantity updates to `0`

## Category: Exceptions & Validation

10. [x] **TestInvalidPrice**
    - **Input**: `OrderType::Buy`, `-10.0` (price), `100` (quantity)
    - **Expected Output**: Throws `std::invalid_argument`

11. [x] **TestZeroPriceThrows**
    - **Input**: `OrderType::Buy`, `0.0` (price), `100` (quantity)
    - **Expected Output**: Throws `std::invalid_argument`

12. [x] **TestInvalidQuantity**
    - **Input**: `OrderType::Buy`, `10.0` (price), `-100` (quantity)
    - **Expected Output**: Throws `std::invalid_argument`

13. [x] **TestInvalidOrderTypeThrows**
    - **Input**: `static_cast<OrderType>(99)` (invalid enum type), `10.0` (price), `100` (quantity)
    - **Expected Output**: Throws `std::invalid_argument`
