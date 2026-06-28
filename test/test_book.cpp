//
// Created by ataip on 6/26/2026.
//
#include <gtest/gtest.h>
#include "../src/Book.h"

class BookTest : public ::testing::Test {
protected:
    Book book;
    BookTest() = default;
};

TEST_F(BookTest, NoMatchingManual) {
    // buy but no matching
    OrderType typeB = OrderType::Buy;
    int quantityBuy = 10;
    book.placeOrder(typeB, 99.05, quantityBuy);
    EXPECT_EQ(quantityBuy, 10);

    // sell but no matching
    OrderType typeS = OrderType::Sell;
    int quantityS = 10;
    book.placeOrder(typeS, 100.5, quantityS);
    EXPECT_EQ(quantityS, 10);
}

TEST_F(BookTest, NoMatching) {
    // buy but no matching
    int quantityBuy = 10;
    Order orderBuy(OrderType::Buy, 99.05, quantityBuy);
    book.placeOrder(orderBuy);
    EXPECT_EQ(quantityBuy, 10);

    // sell but no matching
    int quantityS = 10;
    Order orderSell(OrderType::Sell, 100.5, quantityS);
    book.placeOrder(orderSell);
    EXPECT_EQ(quantityS, 10);
}

TEST_F(BookTest, BidPartialFillsDifferentPriceManual) {
    OrderType typeA = OrderType::Sell;
    int quantityA = 10;
    book.placeOrder(typeA, 99.05, quantityA); // sell with 99.05

    OrderType typeB = OrderType::Sell;
    int quantityB = 10;
    book.placeOrder(typeB, 99.01, quantityB); // sell with 99.01 - best ask

    OrderType typeC = OrderType::Buy;
    int quantityC = 4;
    book.placeOrder(typeC, 99.01, quantityC); // matching price but partial fill
    EXPECT_EQ(quantityC, 0);

    OrderType typeD = OrderType::Buy;
    int quantityD = 10;
    book.placeOrder(typeD, 99.01, quantityD); // if quantityB is 6 left
    EXPECT_EQ(quantityD, 4); // remaining should be 4
}

TEST_F(BookTest, BidPartialFillsDifferentPrice) {
    Order orderA(OrderType::Sell, 99.05, 10);
    book.placeOrder(orderA); // sell with 99.05

    Order orderB(OrderType::Sell, 99.01, 10);
    book.placeOrder(orderB); // sell with 99.01 - best ask

    Order orderC(OrderType::Buy, 99.01, 4);
    book.placeOrder(orderC); // matching price but partial fill
    EXPECT_EQ(orderC.get_quantity(), 0);

    queue<Order> restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.01);
    Order bestAsk = restingAsks.front();
    EXPECT_EQ(bestAsk.get_quantity(), 6);
    EXPECT_EQ(bestAsk.get_id(), orderB.get_id());
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.01).size(), 1);
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.05).size(), 1);
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.01).size(), 0);

    Order orderD(OrderType::Buy, 99.01, 10);
    book.placeOrder(orderD); // if quantity of orderB is 6 left remaining should be 4
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.01).size(), 0);

    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.01);
    EXPECT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 4);

    restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    EXPECT_EQ(restingAsks.size(), 1);
    EXPECT_EQ(restingAsks.front().get_quantity(), 10);
    EXPECT_EQ(restingAsks.front().get_id(), orderA.get_id());
}

TEST_F(BookTest, BidPartialFillsSamePriceManual) {
    OrderType typeA = OrderType::Sell;
    int quantityA = 10;
    book.placeOrder(typeA, 99.05, quantityA); // sell with 99.05

    OrderType typeB = OrderType::Sell;
    int quantityB = 10;
    book.placeOrder(typeB, 99.05, quantityB); // sell with 99.05 but after typeA

    OrderType typeC = OrderType::Buy;
    int quantityC = 12;
    book.placeOrder(typeC, 99.05, quantityC); // buy from A
    EXPECT_EQ(quantityC, 0);
}

TEST_F(BookTest, BidPartialFillsSamePrice) {
    Order orderA(OrderType::Sell, 99.05, 10);
    book.placeOrder(orderA); // sell with 99.05

    Order orderB(OrderType::Sell, 99.05, 10);
    book.placeOrder(orderB); // sell with 99.05 but after orderA

    Order orderC(OrderType::Buy, 99.05, 12);
    book.placeOrder(orderC); // buy from A

    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    queue<Order> restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    EXPECT_TRUE(restingBids.empty());
    EXPECT_EQ(restingAsks.size(), 1);
    EXPECT_EQ(restingAsks.front().get_quantity(), 8);
    EXPECT_EQ(restingAsks.front().get_id(), orderB.get_id());
}

TEST_F(BookTest, BidFullFillsSamePrice) {
    Order orderA(OrderType::Sell, 99.05, 10);
    book.placeOrder(orderA); // sell with 99.05

    Order orderB(OrderType::Sell, 99.05, 12);
    book.placeOrder(orderB); // sell with 99.05

    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.05).size(), 2);
    queue<Order> restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    Order bestAsk = restingAsks.front();
    EXPECT_EQ(bestAsk.get_quantity(), 10);
    EXPECT_EQ(bestAsk.get_id(), orderA.get_id());

    Order orderC(OrderType::Buy, 99.05, 11);
    book.placeOrder(orderC); // buy from A

    restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    EXPECT_EQ(restingAsks.size(), 1);
    bestAsk = restingAsks.front();
    EXPECT_EQ(bestAsk.get_quantity(), 11);
    EXPECT_EQ(bestAsk.get_id(), orderB.get_id());

    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.05).size(), 0);
}

TEST_F(BookTest, AskPartialFillsDifferentPrice) {
    Order orderA(OrderType::Buy, 99.01, 10);
    book.placeOrder(orderA); // buy with 99.01

    Order orderB(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderB); // buy with 99.05 - best bid

    Order orderC(OrderType::Sell, 99.05, 4);
    book.placeOrder(orderC); // matching price but partial fill
    EXPECT_EQ(orderC.get_quantity(), 0);

    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    Order bestBid = restingBids.front();
    EXPECT_EQ(bestBid.get_quantity(), 6);
    EXPECT_EQ(bestBid.get_id(), orderB.get_id());
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.05).size(), 1);
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.01).size(), 1);
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.05).size(), 0);

    Order orderD(OrderType::Sell, 99.05, 10);
    book.placeOrder(orderD); // if quantity of orderB is 6 left remaining should be 4
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.05).size(), 0);

    queue<Order> restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    EXPECT_EQ(restingAsks.size(), 1);
    EXPECT_EQ(restingAsks.front().get_quantity(), 4);

    restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.01);
    EXPECT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 10);
    EXPECT_EQ(restingBids.front().get_id(), orderA.get_id());
}

TEST_F(BookTest, AskSweepsBids) {
    Order orderA(OrderType::Buy, 99.01, 10);
    book.placeOrder(orderA); // bid with 99.01

    Order orderB(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderB); // bid with 99.05 - best bid

    Order orderC(OrderType::Sell, 90.00, 11);
    book.placeOrder(orderC); // aggressive ask sweeps the book

    // Ask should be fully filled
    EXPECT_EQ(orderC.get_quantity(), 0);

    // Best bid (99.05) should be fully filled (removed from book)
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.05).size(), 0);

    // Second best bid (99.01) should be partially filled, remaining 9
    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.01);
    EXPECT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 9);
    EXPECT_EQ(restingBids.front().get_id(), orderA.get_id());
}