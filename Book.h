//
// Created by ataip on 6/24/2026.
//

#ifndef UNTITLED2_ORDERBOOK_H
#define UNTITLED2_ORDERBOOK_H

#include "Order.h"
#include <memory>
#include <queue>
#include <algorithm>

using namespace std;

#define BOOK_DEPTH 10000

struct PriceLevel {
    double price{};
    queue<Order> orders;
};

class Book {
private:
    vector<PriceLevel> bids;
    vector<PriceLevel> asks;
    void makeNewOrder(const Order& newOrder, const OrderType& type, const double& price);
    bool executeOrder(const OrderType& type, const double& price, int& quantity);

public:
    Book () = default;
    ~Book() = default;

    void placeOrder(OrderType &type, const double &price, int &quantity);
    void placeOrder(Order& order);
    void displayOrderAtPrice(double price);

    queue<Order> getRestingOrdersAtPrice(OrderType type, const double& price) const;
};



#endif //UNTITLED2_ORDERBOOK_H
