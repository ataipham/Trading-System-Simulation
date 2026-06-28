//
// Created by ataip on 6/24/2026.
//
#include "Order.h"

int Order::get_id() const {
    return this->id;
}

double Order::get_price() const {
    return this->price;
}

int Order::get_quantity() const {
    return this->quantity;
}

uint64_t Order::get_timestamp() const {
    return this->timestamp;
}

OrderType Order::get_type() const {
    return this->type;
}

void Order::set_quantity(int quantity) {
    if (quantity < 0)
        this->quantity = 0;
    else
        this->quantity = quantity;
}