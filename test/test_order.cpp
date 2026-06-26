#include <gtest/gtest.h>
#include "../Order.h"

TEST(OrderTest, TestInitialization) {
    Order order(OrderType::Buy, 101, 150.5, 100);

    EXPECT_EQ(order.get_id(), 101);
    EXPECT_DOUBLE_EQ(order.get_price(), 150.5);
    EXPECT_EQ(order.get_quantity(), 100);
    EXPECT_EQ(order.get_type(), OrderType::Buy);
}