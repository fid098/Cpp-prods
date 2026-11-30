#include <iomanip>
#include <iostream>
#include "order_book.hpp"

static void add(OrderBook& book, int id, bool is_bid, double price, int qty) {
    const bool ok = book.add_order(id, is_bid, price, qty);
    std::cout << "ADD " << (is_bid ? "BID" : "ASK") << "  AAPL "
              << std::setw(7) << price << "  qty=" << qty << "  id=" << id
              << (ok ? "" : "  -> REJECTED") << "\n";
}

static void print_top(const OrderBook& book) {
    std::cout << "Best bid: " << book.best_bid()
              << "  Best ask: " << book.best_ask()
              << "  Spread: " << book.spread() << "\n\n";
}

int main() {
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "=== Limit Order Book ===\n";

    OrderBook book{"AAPL"};
    add(book, 1, true,   99.50, 200);
    add(book, 2, true,   99.25, 500);
    add(book, 3, false, 100.00, 300);
    add(book, 4, false, 100.25, 150);
    std::cout << "\n";
    book.print_book();
    std::cout << "\n";
    print_top(book);

    // ── Time priority + O(1) cancel from the middle of a queue ──────────────
    std::cout << "Two more bids join the 99.50 level behind order 1:\n";
    add(book, 5, true, 99.50, 100);
    add(book, 6, true, 99.50, 300);
    auto show_queue = [&] {
        std::cout << "  queue at 99.50 (front first):";
        for (int id : book.queue_at(true, 99.50)) std::cout << " " << id;
        std::cout << "  total=" << book.volume_at(true, 99.50) << "\n";
    };
    show_queue();
    std::cout << "Cancel order 5 (middle of the queue):\n";
    book.cancel_order(5);
    show_queue();
    std::cout << "\n";

    // ── Floating-point keys: why prices are stored as ticks ─────────────────
    const double computed = 99.01 + 0.09;   // e.g. a price derived from arithmetic
    std::cout << std::setprecision(17)
              << "99.01 + 0.09 = " << computed << "   (== 99.10? "
              << (computed == 99.10 ? "yes" : "NO") << ")\n"
              << std::setprecision(2);
    add(book, 7, true, 99.10, 50);
    add(book, 8, true, computed, 25);
    std::cout << "  bid levels: " << book.bid_depth()
              << "  volume at 99.10: " << book.volume_at(true, 99.10)
              << "  -> both orders share ONE level (keys are integer ticks)\n";
    std::cout << "Off-grid price 99.255 (not a whole cent):\n";
    std::cout << std::setprecision(3);
    add(book, 10, true, 99.255, 10);
    std::cout << std::setprecision(2) << "\n";

    // ── Matching: an aggressive buy crosses the spread ──────────────────────
    std::cout << "Aggressive BUY 400 @ 100.25 arrives — book is now crossed:\n";
    add(book, 9, true, 100.25, 400);
    for (const Trade& t : book.match())
        std::cout << "  TRADE  buy=" << t.buy_id << " sell=" << t.sell_id
                  << "  " << t.qty << " @ " << t.price << "\n";
    std::cout << "  order 9 remaining qty: " << book.order_qty(9)
              << "  (order 4 still live: " << (book.has_order(4) ? "yes" : "no") << ")\n\n";
    book.print_book();
    std::cout << "\n";
    print_top(book);

    return 0;
}
