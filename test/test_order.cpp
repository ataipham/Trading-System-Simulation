#include <gtest/gtest.h>
#include "../Order.h"

class OrderTest : public ::testing::Test {
protected:
    Order order;

    OrderTest() : order(OrderType::Buy, 101, 150.5, 100) {
        // SetUp
    }
};

TEST_F(OrderTest, TestInitialization) {
    EXPECT_EQ(order.get_id(), 101);
    EXPECT_DOUBLE_EQ(order.get_price(), 150.5);
    EXPECT_EQ(order.get_quantity(), 100);
    EXPECT_EQ(order.get_type(), OrderType::Buy);
}

TEST_F(OrderTest, TestGetOrderType) {
    EXPECT_EQ(order.get_type(), OrderType::Buy);
}

TEST_F(OrderTest, TestGetOrderID) {
    EXPECT_EQ(order.get_id(), 101);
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

TEST_F(OrderTest, TestInvalidID) {
    EXPECT_THROW(
        Order(OrderType::Buy, -101, 150.5, 100),
        std::invalid_argument
    );
}

TEST_F(OrderTest, TestInvalidPrice) {
    EXPECT_THROW(
        Order(OrderType::Buy, 101, -10.0, 100),
        std::invalid_argument
    );
}

TEST_F(OrderTest, TestInvalidQuantity) {
    EXPECT_THROW(
        Order(OrderType::Buy, 101, 10.0, -100),
        std::invalid_argument
    );
}


