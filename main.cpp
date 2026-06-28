#include <iostream>
#include <thread>
#include "src/Book.h"

int main() {
    Book book;
    int q1 = 100;
    book.placeOrder(OrderType::Buy, 99.05, q1);
    int q2 = 200;
    book.placeOrder(OrderType::Buy, 99.05, q2);
    book.displayOrderAtPrice(99.05);

}