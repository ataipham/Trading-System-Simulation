//
// Created by ataip on 6/24/2026.
//
#include "Book.h"
#include <iostream>
#include <algorithm>

#define LOWEST_ASK 0
#define HIGHEST_BID 1
using namespace std;

bool Book::executeOrder(const OrderType &type, const double &price, int& quantity) {
    if (type == OrderType::Buy) {
        // look for lowest Ask
        while (!asks.empty() && quantity > 0) {
            PriceLevel& bestAskLevel = asks.front();
            if (bestAskLevel.price > price) {
                break;
            }

            queue<Order>& q = bestAskLevel.orders;

            while (!q.empty()) {
                Order& o = q.front();
                quantity -= o.get_quantity();

                if (quantity >= 0) {
                    q.pop();
                }
                else {
                    o.set_quantity(-quantity);
                    quantity = 0;
                    break;
                }
            }

            if (q.empty()) {
                asks.erase(asks.begin());
            }
        }

    }
    else {
        // look for highest bid
        while (!bids.empty() && quantity > 0) {
            PriceLevel& bestBidLevel = bids.front();

            if (bestBidLevel.price < price) {
                break; // No more matching prices
            }

            queue<Order>& q = bestBidLevel.orders;

            while (!q.empty()) {
                Order& o = q.front();
                quantity -= o.get_quantity();

                if (quantity >= 0) {
                    q.pop(); // fully filled resting order
                } 
                else {
                    o.set_quantity(-quantity); // partially filled resting order
                    quantity = 0; // our incoming order is fully filled
                    break;
                }
            }

            if (q.empty()) {
                bids.erase(bids.begin()); // remove empty price level
            }
        }
    }
    return quantity == 0;
}

void Book::makeNewOrder(const Order& newOrder, const OrderType& type, const double& price) {

    if (type == OrderType::Buy) {
        auto it = lower_bound(bids.begin(), bids.end(), price,
            [](const PriceLevel& level, double p) {return level.price > p;});
        if (it != bids.end() && it->price == price) {
            it->orders.push(newOrder);
        }
        else {
            it = bids.insert(it, {price, std::queue<Order>()});
            it->orders.push(newOrder);
        }
    }
    else {
        auto it = lower_bound(asks.begin(), asks.end(), price,
            [](const PriceLevel& level, double p) {return level.price < p;});
        if (it != asks.end() && it->price == price) {
            it->orders.push(newOrder);
        }
        else {
            it = asks.insert(it, {price, std::queue<Order>()});
            it->orders.push(newOrder);
        }
    }
}

void Book::placeOrder(OrderType& type, const double& price, int& quantity)
{

    if (executeOrder(type, price, quantity) == false) {
        const Order newOrder(type, price, quantity);
        makeNewOrder(newOrder, type, price);
    }
}

void Book::placeOrder(Order &order) {
    OrderType type = order.get_type();
    double price = order.get_price();
    int quantity = order.get_quantity();

    bool fullyFilled = executeOrder(type, price, quantity);
    // We must ALWAYS update the order's quantity, even if it was fully filled (to set it to 0)
    order.set_quantity(quantity);

    if (!fullyFilled) {
        makeNewOrder(order, type, price);
    }
}

queue<Order> Book::getRestingOrderAtPrice(OrderType type, const double &price) const {
    if (type == OrderType::Buy) {
        auto it = lower_bound(bids.begin(), bids.end(), price,
            [](const PriceLevel& level, double p) {return level.price > p;});
        if (it != bids.end() && it->price == price) {
            return it->orders;
        }
    } else {
        auto it = lower_bound(asks.begin(), asks.end(), price,
            [](const PriceLevel& level, double p) {return level.price < p;});
        if (it != asks.end() && it->price == price) {
            return it->orders;
        }
    }

    return {};
}

void Book::displayOrderAtPrice(double price)
{
    bool found = false;
    
    auto bidIt = std::lower_bound(bids.begin(), bids.end(), price, [](const PriceLevel& level, double p) { return level.price > p; });
    if (bidIt != bids.end() && bidIt->price == price) {
        found = true;
        queue<Order> q = bidIt->orders;
        cout << "--- Bids at " << price << " ---\n";
        while (!q.empty()) {
            Order o = q.front();
            cout << "ID: " << o.get_id() << " | Qty: " << o.get_quantity() << " | Time: " << o.get_timestamp() << "\n";
            q.pop();
        }
    }

    auto askIt = std::lower_bound(asks.begin(), asks.end(), price, [](const PriceLevel& level, double p) { return level.price < p; });
    if (askIt != asks.end() && askIt->price == price) {
        found = true;
        queue<Order> q = askIt->orders;
        cout << "--- Asks at " << price << " ---\n";
        while (!q.empty()) {
            Order o = q.front();
            cout << "ID: " << o.get_id() << " | Qty: " << o.get_quantity() << " | Time: " << o.get_timestamp() << "\n";
            q.pop();
        }
    }
    
    if (!found) {
        cout << "No orders found at price " << price << "\n";
    }
}
