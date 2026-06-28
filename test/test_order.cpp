#include <gtest/gtest.h>
#include "../src/Order.h"

class OrderTest : public ::testing::Test {
protected:
    Order order;

    OrderTest() : order(OrderType::Buy, 150.5, 100) {
        // SetUp
    }
};

TEST_F(OrderTest, TestInitialization) {
    EXPECT_DOUBLE_EQ(order.get_price(), 150.5);
    EXPECT_EQ(order.get_quantity(), 100);
    EXPECT_EQ(order.get_type(), OrderType::Buy);
}

TEST_F(OrderTest, TestGetOrderType) {
    EXPECT_EQ(order.get_type(), OrderType::Buy);
}

TEST_F(OrderTest, TestGetPrice) {
    EXPECT_TRUE(order.get_price() - 150.5 < 1e-5);
}

TEST_F(OrderTest, TestGetQuantity) {
    EXPECT_EQ(order.get_quantity(), 100);
}

TEST_F(OrderTest, TestSetQuantity) {
    order.set_quantity(200);
    EXPECT_EQ(order.get_quantity(), 200);
}

TEST_F(OrderTest, TestInvalidPrice) {
    EXPECT_THROW(
        Order(OrderType::Buy, -10.0, 100),
        std::invalid_argument
    );
}

TEST_F(OrderTest, TestInvalidQuantity) {
    EXPECT_THROW(
        Order(OrderType::Buy, 10.0, -100),
        std::invalid_argument
    );
}

TEST_F(OrderTest, TestInitializationSellOrder) {
    Order sellOrder(OrderType::Sell, 50.0, 200);
    EXPECT_DOUBLE_EQ(sellOrder.get_price(), 50.0);
    EXPECT_EQ(sellOrder.get_quantity(), 200);
    EXPECT_EQ(sellOrder.get_type(), OrderType::Sell);
}

TEST_F(OrderTest, TestZeroQuantityInitialization) {
    EXPECT_NO_THROW(Order(OrderType::Buy, 150.5, 0));
}

TEST_F(OrderTest, TestSetQuantityZero) {
    order.set_quantity(0);
    EXPECT_EQ(order.get_quantity(), 0);
}

TEST_F(OrderTest, TestSetQuantityNegative) {
    order.set_quantity(-10);
    EXPECT_EQ(order.get_quantity(), 0);
}

TEST_F(OrderTest, TestZeroPriceThrows) {
    EXPECT_THROW(
        Order(OrderType::Buy, 0.0, 100),
        std::invalid_argument
    );
}

TEST_F(OrderTest, TestInvalidOrderTypeThrows) {
    EXPECT_THROW(
        Order(static_cast<OrderType>(99), 10.0, 100),
        std::invalid_argument
    );
}

