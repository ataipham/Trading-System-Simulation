//
// Created by ataip on 6/26/2026.
//
#include <gtest/gtest.h>
#include "../examples/SweepScenario.h"

#include <stdexcept>
#include <utility>

using std::queue;

namespace {
template<typename Price>
concept CanSubmitTickPrice = requires(Book& book, Price price) {
    book.submitLimitOrder(OrderType::Sell, price, 1);
};

static_assert(CanSubmitTickPrice<int> && CanSubmitTickPrice<PriceTicks>);
static_assert(!CanSubmitTickPrice<float>);
static_assert(!CanSubmitTickPrice<double>);
static_assert(!CanSubmitTickPrice<long double>);
}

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

TEST_F(BookTest, PlaceOrderEmptyBook) {
    Order orderBuy(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderBuy);
    
    // Quantity should remain 10 (no fills)
    EXPECT_EQ(orderBuy.get_quantity(), 10);
    
    // Order should be resting in the book at 99.05
    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    EXPECT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 10);
    EXPECT_EQ(restingBids.front().get_id(), orderBuy.get_id());
    
    // Sell side should be empty
    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.05).size(), 0);
}

TEST_F(BookTest, AskPartialFillsSamePrice) {
    Order orderA(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderA); // bid with 99.05

    Order orderB(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderB); // bid with 99.05 but after orderA

    Order orderC(OrderType::Sell, 99.05, 12);
    book.placeOrder(orderC); // sell to A

    queue<Order> restingAsks = book.getRestingOrdersAtPrice(OrderType::Sell, 99.05);
    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    EXPECT_TRUE(restingAsks.empty());
    EXPECT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 8);
    EXPECT_EQ(restingBids.front().get_id(), orderB.get_id());
}

TEST_F(BookTest, AskFullFillsSamePrice) {
    Order orderA(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderA); // bid with 99.05

    Order orderB(OrderType::Buy, 99.05, 12);
    book.placeOrder(orderB); // bid with 99.05

    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Buy, 99.05).size(), 2);
    queue<Order> restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    Order bestBid = restingBids.front();
    EXPECT_EQ(bestBid.get_quantity(), 10);
    EXPECT_EQ(bestBid.get_id(), orderA.get_id());

    Order orderC(OrderType::Sell, 99.05, 11);
    book.placeOrder(orderC); // sell to A and partially to B

    restingBids = book.getRestingOrdersAtPrice(OrderType::Buy, 99.05);
    EXPECT_EQ(restingBids.size(), 1);
    bestBid = restingBids.front();
    EXPECT_EQ(bestBid.get_quantity(), 11);
    EXPECT_EQ(bestBid.get_id(), orderB.get_id());

    EXPECT_EQ(book.getRestingOrdersAtPrice(OrderType::Sell, 99.05).size(), 0);
}

TEST_F(BookTest, BidSweepsAsks) {
    const auto sellers = sweep_demo::seed(book);
    EXPECT_EQ(sellers.first, 1);
    EXPECT_EQ(sellers.second, 2);

    Order buy(OrderType::Buy, 100.00, 25);
    const auto receipt = book.placeOrder(buy);
    EXPECT_EQ(receipt.orderId, 3);
    EXPECT_EQ(receipt.orderId, buy.get_id());
    EXPECT_EQ(receipt.status, OrderStatus::PartiallyFilled);
    EXPECT_EQ(receipt.filledQuantity, 20);
    EXPECT_EQ(receipt.remainingQuantity, 5);
    EXPECT_EQ(receipt.acceptedSequence, 5);
    EXPECT_EQ(receipt.finalSequence, 8);
    const std::vector<Fill> expectedFills{
        {receipt.orderId, sellers.first, 9'901, 10, 6},
        {receipt.orderId, sellers.second, 9'905, 10, 7},
    };
    EXPECT_EQ(receipt.fills, expectedFills);

    EXPECT_TRUE(book.getRestingOrdersAtTicks(OrderType::Sell, 9'901).empty());
    EXPECT_TRUE(book.getRestingOrdersAtTicks(OrderType::Sell, 9'905).empty());
    EXPECT_EQ(buy.get_quantity(), 5);
    const auto restingBids = book.getRestingOrdersAtTicks(OrderType::Buy, 10'000);
    ASSERT_EQ(restingBids.size(), 1);
    EXPECT_EQ(restingBids.front().get_quantity(), 5);
    EXPECT_EQ(restingBids.front().get_id(), receipt.orderId);

    Book freshBook;
    sweep_demo::seed(freshBook);
    EXPECT_EQ(freshBook.submitLimitOrder(OrderType::Buy, sweep_demo::buyLimit, sweep_demo::buyQuantity), receipt);
}

TEST_F(BookTest, InvalidSellLeavesRestingBidUntouched) {
    const auto bid = book.submitLimitOrder(OrderType::Buy, 9'905, 10);
    int quantity = 10;
    EXPECT_THROW(book.placeOrder(OrderType::Sell, -1.00, quantity), std::invalid_argument);
    EXPECT_EQ(quantity, 10);

    const auto resting = book.getRestingOrdersAtTicks(OrderType::Buy, 9'905);
    ASSERT_EQ(resting.size(), 1);
    EXPECT_EQ(resting.front().get_id(), bid.orderId);
    EXPECT_EQ(resting.front().get_quantity(), 10);

    const auto sell = book.submitLimitOrder(OrderType::Sell, 9'900, 10);
    EXPECT_EQ(sell.orderId, bid.orderId + 1);
    EXPECT_EQ(sell.acceptedSequence, bid.finalSequence + 1);
    EXPECT_EQ(sell.status, OrderStatus::Filled);
    EXPECT_EQ(sell.remainingQuantity, 0);
    const std::vector<Fill> expectedFills{{sell.orderId, bid.orderId, 9'905, 10, sell.finalSequence}};
    EXPECT_EQ(sell.fills, expectedFills);
    EXPECT_TRUE(book.getRestingOrdersAtTicks(OrderType::Buy, 9'905).empty());
}

TEST_F(BookTest, CancelsOnlyTheUnfilledRemainder) {
    sweep_demo::seed(book);
    const auto buy = book.submitLimitOrder(OrderType::Buy, sweep_demo::buyLimit, sweep_demo::buyQuantity);

    const auto result = book.cancelOrder(buy.orderId);
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, (CancellationReceipt{buy.orderId, 5, buy.finalSequence + 1}));
    EXPECT_TRUE(book.getRestingOrders(OrderType::Buy).empty());
    EXPECT_FALSE(book.cancelOrder(buy.orderId).has_value());
    EXPECT_FALSE(book.cancelOrder(buy.fills.front().restingOrderId).has_value());
    EXPECT_EQ(book.getLastSequence(), result->sequence);
}

TEST_F(BookTest, CancellingTheMiddleOrderPreservesPriceLevelFifo) {
    const auto first = book.submitLimitOrder(OrderType::Sell, 9'901, 10);
    const auto middle = book.submitLimitOrder(OrderType::Sell, 9'901, 10);
    const auto last = book.submitLimitOrder(OrderType::Sell, 9'901, 10);
    ASSERT_TRUE(book.cancelOrder(middle.orderId).has_value());

    const auto buy = book.submitLimitOrder(OrderType::Buy, 9'901, 15);
    ASSERT_EQ(buy.fills.size(), 2);
    EXPECT_EQ(buy.fills[0].restingOrderId, first.orderId);
    EXPECT_EQ(buy.fills[1].restingOrderId, last.orderId);
    const auto resting = book.getRestingOrders(OrderType::Sell);
    ASSERT_EQ(resting.size(), 1);
    EXPECT_EQ(resting.front().get_id(), last.orderId);
    EXPECT_EQ(resting.front().get_quantity(), 5);
}

TEST_F(BookTest, CancelsAfterPriceLevelsMove) {
    const auto original = book.submitLimitOrder(OrderType::Sell, 10'000, 10);
    for (PriceTicks price = 9'999; price >= 9'950; --price) {
        static_cast<void>(book.submitLimitOrder(OrderType::Sell, price, 1));
    }

    const auto buy = book.submitLimitOrder(OrderType::Buy, 10'000, 54);
    ASSERT_EQ(buy.fills.size(), 51);
    EXPECT_EQ(buy.fills.back().restingOrderId, original.orderId);
    EXPECT_FALSE(book.cancelOrder(buy.fills.front().restingOrderId).has_value());
    EXPECT_EQ(book.cancelOrder(original.orderId),
              (CancellationReceipt{original.orderId, 6, buy.finalSequence + 1}));
    EXPECT_TRUE(book.getRestingOrders(OrderType::Sell).empty());
}

TEST_F(BookTest, CopyingAndMovingKeepsOrderIndexesIndependent) {
    const auto bid = book.submitLimitOrder(OrderType::Buy, 9'900, 10);
    Book copy = book;
    Book assigned;
    const auto previous = assigned.submitLimitOrder(OrderType::Sell, 9'800, 1);
    ASSERT_EQ(previous.orderId, bid.orderId);
    assigned = book;
    Book moved = std::move(assigned);

    const CancellationReceipt expected{bid.orderId, 10, bid.finalSequence + 1};
    EXPECT_EQ(copy.cancelOrder(bid.orderId), expected);
    EXPECT_EQ(moved.cancelOrder(bid.orderId), expected);
    EXPECT_EQ(book.cancelOrder(bid.orderId), expected);
    EXPECT_TRUE(copy.getRestingOrders(OrderType::Buy).empty());
    EXPECT_TRUE(moved.getRestingOrders(OrderType::Buy).empty());
    EXPECT_TRUE(moved.getRestingOrders(OrderType::Sell).empty());
    EXPECT_TRUE(book.getRestingOrders(OrderType::Buy).empty());
}

TEST_F(BookTest, GetRestingOrdersNonExistentPrice) {
    queue<Order> bids = book.getRestingOrdersAtPrice(OrderType::Buy, 123.45);
    EXPECT_TRUE(bids.empty());
    
    queue<Order> asks = book.getRestingOrdersAtPrice(OrderType::Sell, 123.45);
    EXPECT_TRUE(asks.empty());
}

TEST_F(BookTest, DisplayOrderAtPrice) {
    Order orderBuy(OrderType::Buy, 99.05, 10);
    book.placeOrder(orderBuy);

    testing::internal::CaptureStdout();
    book.displayOrderAtPrice(99.05);
    std::string output = testing::internal::GetCapturedStdout();
    EXPECT_NE(output.find("Bids at 99.05"), std::string::npos);
    
    testing::internal::CaptureStdout();
    book.displayOrderAtPrice(100.00);
    output = testing::internal::GetCapturedStdout();
    EXPECT_NE(output.find("No orders found at price 100"), std::string::npos);
}
