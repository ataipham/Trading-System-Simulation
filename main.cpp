#include <iostream>
#include <thread>
#include "Book.h"

int main() {
    Book book;
    book.placeOrder(OrderType::Buy, 99.05, 100);
    book.placeOrder(OrderType::Buy, 99.05, 200);
    book.displayOrderAtPrice(99.05);

}