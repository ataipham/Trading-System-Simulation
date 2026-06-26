//
// Created by ataip on 6/24/2026.
//

#ifndef UNTITLED2_ORDER_H
#define UNTITLED2_ORDER_H

#include <chrono>
#include <cstdint>
#include <list>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <iostream>

#define TIME_PRECISION 10000000

using namespace std;
enum class OrderType {
    Buy = 0,
    Sell = 1,
};

inline uint64_t timestamp_ms() {
    return chrono::duration_cast<chrono::microseconds>(
        chrono::system_clock::now().time_since_epoch()
    ).count();
}

class Order {
private:
    int id;
    double price;
    int quantity;
    OrderType type;
    uint64_t timestamp;
public:
    Order(const OrderType type, const int id, const double price, const int quantity) :
        type(type),
        id(id), price(price), quantity(quantity), timestamp(timestamp_ms() % TIME_PRECISION) {}

    [[nodiscard]] int get_id() const;
    [[nodiscard]] double get_price() const;
    [[nodiscard]] int get_quantity() const;
    [[nodiscard]] OrderType get_type() const;
    [[nodiscard]] uint64_t get_timestamp() const;

    void set_quantity(int quantity);

};

#endif //UNTITLED2_ORDER_H
