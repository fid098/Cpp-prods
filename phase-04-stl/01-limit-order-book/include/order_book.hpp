#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <ostream>
#include <ranges>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// Prices as integer TICKS.
//
// Floating-point keys are a classic order-book bug: 0.1 + 0.2 != 0.3, so two
// orders at "the same" price could land in different map entries. Exchanges
// store prices as integers (here: 1 tick = $0.01). The public API still takes
// and returns double; conversion happens once, at the boundary.
// ─────────────────────────────────────────────────────────────────────────────
using Ticks = std::int64_t;
inline constexpr int kTicksPerDollar = 100;

inline Ticks  to_ticks(double price) { return std::llround(price * kTicksPerDollar); }
inline double to_price(Ticks t)      { return static_cast<double>(t) / kTicksPerDollar; }

// True if `price` is a whole number of ticks (e.g. 99.50 yes, 99.505 no).
inline bool on_tick_grid(double price) {
    return std::abs(price * kTicksPerDollar - static_cast<double>(to_ticks(price))) < 1e-6;
}

// An execution produced by match().
struct Trade {
    int    buy_id{0};
    int    sell_id{0};
    double price{0.0};
    int    qty{0};
};

class OrderBook {
public:
    explicit OrderBook(std::string symbol = "") : symbol_{std::move(symbol)} {}

    // Adds a resting limit order. Returns false if the id already exists or
    // the order is invalid (qty <= 0, price <= 0, or price not on the tick grid).
    bool add_order(int id, bool is_bid, double price, int qty);

    // Cancels an order by id in O(1) (+ O(log n) only if its level empties).
    // Returns false if not found.
    bool cancel_order(int id);

    // While the book is crossed (best bid >= best ask), trade the oldest order
    // at the best bid against the oldest order at the best ask.
    // Returns every trade executed, in order.
    std::vector<Trade> match();

    // Highest bid / lowest ask. 0.0 if that side is empty.
    double best_bid() const { return bids_.empty() ? 0.0 : to_price(bids_.rbegin()->first); }
    double best_ask() const { return asks_.empty() ? 0.0 : to_price(asks_.begin()->first); }

    // best_ask - best_bid; 0.0 if either side is empty (no meaningful spread).
    double spread() const {
        if (bids_.empty() || asks_.empty()) return 0.0;
        return to_price(asks_.begin()->first - bids_.rbegin()->first);
    }

    // Number of distinct price LEVELS on each side (not number of orders).
    int bid_depth() const { return static_cast<int>(bids_.size()); }
    int ask_depth() const { return static_cast<int>(asks_.size()); }

    int  order_count()       const { return static_cast<int>(orders_.size()); }
    bool has_order(int id)   const { return orders_.contains(id); }   // C++20

    // Remaining (unfilled) qty of a live order; 0 if unknown/fully filled.
    int order_qty(int id) const {
        auto it = orders_.find(id);
        return it == orders_.end() ? 0 : it->second.pos->qty;
    }

    // Total resting qty at one price on one side; 0 if no such level.
    int volume_at(bool is_bid, double price) const {
        const auto& book = is_bid ? bids_ : asks_;
        auto it = book.find(to_ticks(price));
        return it == book.end() ? 0 : it->second.total_qty;
    }

    // Ids at a price level in time priority (front = next to trade).
    std::vector<int> queue_at(bool is_bid, double price) const;

    // Ladder view: asks high→low on top, bids high→low below, so the two
    // best prices meet in the middle.
    void print_book(std::ostream& os = std::cout) const;

private:
    // One resting order inside a price level's FIFO queue.
    struct RestingOrder {
        int id;
        int qty;
        std::uint64_t seq;   // arrival sequence: smaller = older
    };

    // All orders at one price. std::list (not std::queue) because cancel must
    // remove from the MIDDLE, and list::erase(iterator) is O(1). List
    // iterators also stay valid when OTHER elements are inserted/erased.
    struct PriceLevel {
        int                     total_qty{0};
        std::list<RestingOrder> queue;
    };

    using Ladder = std::map<Ticks, PriceLevel>;   // sorted ascending by price

    // Where a live order lives, so cancel can jump straight to it.
    struct Locator {
        bool                              is_bid;
        Ticks                             price;
        std::list<RestingOrder>::iterator pos;   // its node in level.queue
    };

    Ladder& side(bool is_bid) { return is_bid ? bids_ : asks_; }

    // Remove one order's node (and its level, if now empty) + its locator.
    void erase_order(std::unordered_map<int, Locator>::iterator loc_it);

    std::string symbol_;
    Ladder bids_;   // best bid = rbegin() (highest key)
    Ladder asks_;   // best ask = begin()  (lowest key)
    std::unordered_map<int, Locator> orders_;   // id → location, O(1) average
    std::uint64_t next_seq_{0};
};

// ── Implementations ─────────────────────────────────────────────────────────

inline bool OrderBook::add_order(int id, bool is_bid, double price, int qty) {
    if (qty <= 0 || price <= 0.0 || !on_tick_grid(price)) return false;
    if (orders_.contains(id)) return false;

    const Ticks t = to_ticks(price);
    // operator[] on a map: finds the level, or default-constructs an empty one.
    PriceLevel& level = side(is_bid)[t];
    level.queue.push_back({id, qty, next_seq_++});   // back of queue = newest
    level.total_qty += qty;

    // std::prev(end()) = iterator to the element we just pushed.
    orders_.emplace(id, Locator{is_bid, t, std::prev(level.queue.end())});
    return true;
}

inline void OrderBook::erase_order(std::unordered_map<int, Locator>::iterator loc_it) {
    const Locator& loc = loc_it->second;
    Ladder& book  = side(loc.is_bid);
    auto level_it = book.find(loc.price);   // O(log n)

    level_it->second.total_qty -= loc.pos->qty;
    level_it->second.queue.erase(loc.pos);  // O(1) — the whole point of std::list
    if (level_it->second.queue.empty()) book.erase(level_it);

    orders_.erase(loc_it);
}

inline bool OrderBook::cancel_order(int id) {
    auto it = orders_.find(id);
    if (it == orders_.end()) return false;
    erase_order(it);
    return true;
}

inline std::vector<Trade> OrderBook::match() {
    std::vector<Trade> trades;

    while (!bids_.empty() && !asks_.empty()) {
        auto bid_level = std::prev(bids_.end());   // highest bid
        auto ask_level = asks_.begin();            // lowest ask
        if (bid_level->first < ask_level->first) break;   // not crossed → done

        RestingOrder& buy  = bid_level->second.queue.front();   // oldest at level
        RestingOrder& sell = ask_level->second.queue.front();

        const int qty = std::min(buy.qty, sell.qty);
        // The order that was resting first (the "maker") sets the price.
        const Ticks px = buy.seq < sell.seq ? bid_level->first : ask_level->first;
        trades.push_back({buy.id, sell.id, to_price(px), qty});

        buy.qty  -= qty;  bid_level->second.total_qty -= qty;
        sell.qty -= qty;  ask_level->second.total_qty -= qty;

        // Fully filled orders leave the book. Copy ids first: erase_order may
        // destroy the nodes `buy`/`sell` refer to.
        const int buy_id = buy.id, sell_id = sell.id;
        const bool buy_done = buy.qty == 0, sell_done = sell.qty == 0;
        if (buy_done)  erase_order(orders_.find(buy_id));
        if (sell_done) erase_order(orders_.find(sell_id));
    }
    return trades;
}

inline std::vector<int> OrderBook::queue_at(bool is_bid, double price) const {
    std::vector<int> ids;
    const auto& book = is_bid ? bids_ : asks_;
    if (auto it = book.find(to_ticks(price)); it != book.end()) {   // if-with-initializer
        ids.reserve(it->second.queue.size());
        std::ranges::transform(it->second.queue, std::back_inserter(ids),
                               &RestingOrder::id);   // project each element to .id
    }
    return ids;
}

inline void OrderBook::print_book(std::ostream& os) const {
    const auto old_flags = os.flags();
    const auto old_prec  = os.precision();
    os << std::fixed << std::setprecision(2);

    os << "Order Book" << (symbol_.empty() ? "" : " — " + symbol_) << "\n";
    os << "  ASKS:\n";
    // Reverse iteration over asks: highest price first, best ask last.
    for (auto it = asks_.rbegin(); it != asks_.rend(); ++it)
        os << "    " << std::setw(7) << to_price(it->first)
           << "  " << std::setw(5) << it->second.total_qty << "\n";
    os << "  --------\n";
    os << "  BIDS:\n";
    // Reverse iteration over bids: best (highest) bid first.
    for (const auto& [price, level] : std::views::reverse(bids_))   // structured binding
        os << "    " << std::setw(7) << to_price(price)
           << "  " << std::setw(5) << level.total_qty << "\n";

    os.flags(old_flags);       // leave the caller's stream as we found it
    os.precision(old_prec);
}
