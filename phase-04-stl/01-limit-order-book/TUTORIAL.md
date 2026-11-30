# Tutorial — Limit Order Book

Phase 4 is about choosing the **right standard container for each job**. An order book is a perfect first exercise, because it needs three different operations to be fast at the same time:

| Operation | How often | Container that makes it fast |
|---|---|---|
| "What's the best bid / ask?" | constantly | `std::map` (sorted) |
| "Cancel order #8812" | constantly | `std::unordered_map` (hash lookup) |
| "Remove this order from the middle of its queue" | on every cancel | `std::list` (O(1) erase by iterator) |

No single container does all three. The design is three containers that point into each other.

---

## Step 1 — What a Limit Order Book Is

- A **bid** is "I'll buy up to *qty* at *price* or lower". An **ask** is "I'll sell at *price* or higher".
- Orders at the same price form a **price level**. Within a level, orders are served **first come, first served**. That's **price-time priority**: better price wins, and at equal price, earlier wins.
- **Best bid** = highest bid. **Best ask** = lowest ask. **Spread** = best ask − best bid.
- If best bid ≥ best ask, the book is **crossed**: a buyer and a seller agree, so they **trade**.

---

## Step 2 — Prices as Integer Ticks (not `double` keys)

The skeleton used `std::map<double, PriceLevel>`. Run the demo and you'll see why that's dangerous:

```
99.01 + 0.09 = 99.10000000000000853   (== 99.10? NO)
```

With `double` keys, an order priced by arithmetic would create a *second* "99.10" level that no one could find with `find(99.10)`. Exchanges avoid this by storing prices as **integers**:

```cpp
using Ticks = std::int64_t;                 // 1 tick = $0.01
inline Ticks  to_ticks(double p) { return std::llround(p * 100); }
inline double to_price(Ticks t)  { return static_cast<double>(t) / 100; }
```

`llround` snaps `99.10000000000000853 * 100` to `9910`, so both orders share one level. Convert **once, at the boundary**: the public API takes `double`, and everything inside uses `Ticks`. Prices that aren't a whole number of ticks (`99.255`) are rejected, just like a real exchange rejects off-tick prices.

> General rule: **never use floating-point values as map keys or compare them with `==`.**

---

## Step 3 — `std::map`: Sorted Price Levels

```cpp
using Ladder = std::map<Ticks, PriceLevel>;   // always sorted ascending by key
Ladder bids_;   // best bid = highest key  = bids_.rbegin()
Ladder asks_;   // best ask = lowest key   = asks_.begin()
```

`std::map` is a balanced binary search tree (usually red-black). Insert, find, and erase are **O(log n)**, and iterating visits keys **in sorted order**. That's exactly what a price ladder needs.

| Iterator | Points to |
|---|---|
| `begin()` | smallest key |
| `end()` | **one past** the largest key. Never dereference it! |
| `rbegin()` | largest key (reverse iterator) |
| `std::prev(end())` | largest key, as a *normal* iterator (useful when you need to `erase` it) |

**`operator[]` vs `find`:**
```cpp
PriceLevel& level = bids_[t];   // creates an empty level if t isn't there: good for add
auto it = bids_.find(t);        // never creates; returns end() if missing: good for lookups
```
Using `operator[]` in a *lookup* is a common bug: it silently inserts empty levels, and they inflate `bid_depth()`. That's why `volume_at` and `queue_at` use `find`.

*Alternative:* `std::map<Ticks, PriceLevel, std::greater<>>` sorts bids descending, so `begin()` is the best bid on both sides. We didn't, because then `bids_` and `asks_` would have different types, and `side(is_bid)` couldn't return one `Ladder&`.

> **Docs:** https://en.cppreference.com/w/cpp/container/map

---

## Step 4 — `std::list`: The Queue Inside a Level

The skeleton used `std::queue<int>` for each level's FIFO. A `std::queue` only lets you touch the front and the back. So when order #5 was cancelled from the *middle* of a queue, its id stayed there as a ghost, and matching would later try to trade it. (Test: `CancelledOrderNeverTrades`.)

```cpp
struct RestingOrder { int id; int qty; std::uint64_t seq; };
struct PriceLevel {
    int total_qty{0};
    std::list<RestingOrder> queue;   // front = oldest = next to trade
};
```

`std::list` is a doubly-linked list. Its superpower is that **if you hold an iterator to a node, you can erase that node in O(1)**, and erasing or inserting *other* nodes never invalidates your iterator. So when an order is added, we save an iterator to its node:

```cpp
level.queue.push_back({id, qty, next_seq_++});
orders_.emplace(id, Locator{is_bid, t, std::prev(level.queue.end())});
//                                     ^ iterator to the node we just added
```

### Iterator invalidation: the rule that makes or breaks this design

| Container | Insert invalidates… | Erase invalidates… |
|---|---|---|
| `std::vector` | **all** iterators if it reallocates | everything after the erased element |
| `std::list` | nothing | only the erased element |
| `std::map` | nothing | only the erased element |
| `std::unordered_map` | all *iterators* on rehash (references stay valid) | only the erased element |

Storing `std::vector` iterators long-term would be a bug waiting to happen. `std::list` and `std::map` iterators are stable, so storing them is safe.

> **Docs:** https://en.cppreference.com/w/cpp/container#Iterator_invalidation

---

## Step 5 — `std::unordered_map`: Find Any Order by Id

```cpp
struct Locator {
    bool  is_bid;
    Ticks price;                              // which level (map key)
    std::list<RestingOrder>::iterator pos;    // which node in that level's queue
};
std::unordered_map<int, Locator> orders_;
```

`std::unordered_map` is a hash table: **O(1) average** lookup, with no ordering. We never need orders sorted by id, so paying for `std::map`'s O(log n) ordering would be waste.

```cpp
orders_.contains(id)        // C++20: clearer than count(id) > 0
orders_.find(id)            // iterator, or end() if missing
orders_.emplace(id, loc)    // construct the entry in place
```

### Cancel = all three containers working together

```cpp
void erase_order(std::unordered_map<int, Locator>::iterator loc_it) {
    const Locator& loc = loc_it->second;           // O(1) hash lookup (done by caller)
    Ladder& book  = side(loc.is_bid);
    auto level_it = book.find(loc.price);          // O(log levels)
    level_it->second.total_qty -= loc.pos->qty;
    level_it->second.queue.erase(loc.pos);         // O(1) list erase
    if (level_it->second.queue.empty()) book.erase(level_it);   // drop empty level
    orders_.erase(loc_it);
}
```

The skeleton removed a level when `total_qty <= 0`. Checking `queue.empty()` is more direct: a level exists exactly when it has orders.

---

## Step 6 — Matching

```cpp
while (!bids_.empty() && !asks_.empty()) {
    auto bid_level = std::prev(bids_.end());   // highest bid
    auto ask_level = asks_.begin();            // lowest ask
    if (bid_level->first < ask_level->first) break;   // not crossed → done

    RestingOrder& buy  = bid_level->second.queue.front();   // time priority
    RestingOrder& sell = ask_level->second.queue.front();
    const int   qty = std::min(buy.qty, sell.qty);
    const Ticks px  = buy.seq < sell.seq ? bid_level->first : ask_level->first;
    ...reduce both, erase whichever is fully filled...
}
```

- **Trade price = the resting (older) order's price.** If an ask rests at 100.00 and a bid for 101.00 arrives, the buyer pays 100.00. That's called *price improvement*. `seq` (the arrival counter) tells us which order was resting first.
- **Partial fills:** `min(buy.qty, sell.qty)` trades, and whichever side has qty left stays at the front of its queue for the next loop iteration.
- **Iterator safety:** `erase_order` can destroy the nodes that `buy`, `sell`, `bid_level`, and `ask_level` refer to. So we copy the ids into locals *before* erasing, and we fetch fresh iterators at the top of every loop iteration instead of reusing old ones.

*Real exchanges* match an order the moment it arrives, so the book is never left crossed. Here `match()` is a separate call, as the README asks. Making `add_order` call `match()` itself is a good exercise.

---

## Step 7 — Printing: Reverse Iteration and Testable Output

```cpp
void print_book(std::ostream& os = std::cout) const {
    for (auto it = asks_.rbegin(); it != asks_.rend(); ++it) { ... }        // asks high→low
    for (const auto& [price, level] : std::views::reverse(bids_)) { ... }   // bids high→low
}
```

- Both loops walk **backwards**: one uses explicit reverse iterators, the other C++20's `std::views::reverse`. They're two spellings of the same idea.
- `const auto& [price, level]` is a **structured binding**. A map element is a `std::pair<const Ticks, PriceLevel>`, and this unpacks it into two names.
- **Taking `std::ostream&`** instead of hard-coding `std::cout` lets tests print into a `std::ostringstream` and inspect the text (test: `Print.LadderOrder`).
- `print_book` saves and restores the stream's flags and precision, so calling it doesn't change how *your* later output is formatted (test: `Print.DoesNotChangeStreamFormatting`).

`queue_at` shows one more C++20 tool:

```cpp
std::ranges::transform(level.queue, std::back_inserter(ids), &RestingOrder::id);
```

This reads as "for each element of the queue, take its `.id` and append it to `ids`". `&RestingOrder::id` is a **projection** (a pointer to a member), and `std::back_inserter` turns assignment into `push_back`.

---

## Complexity Summary

| Operation | Cost |
|---|---|
| `add_order` | O(log L) (L = price levels on that side) |
| `cancel_order` | O(1) average lookup + O(log L) level find |
| `best_bid` / `best_ask` | O(1) (`begin`/`rbegin` are cached by the tree) |
| `match` | O(log L) per trade |

---

## Common Pitfalls

| Mistake | Consequence | Fix |
|---|---|---|
| `double` map keys | Same price split across two levels | Integer ticks |
| `std::queue` per level | Cancelled ids linger and get matched | `std::list` + stored iterator |
| `begin()` for best bid | Returns the *worst* bid | `rbegin()` / `std::prev(end())` |
| `book[price]` in a lookup | Silently inserts empty levels | `find()` |
| Dereferencing `end()` | Undefined behaviour | Check `empty()` / compare with `end()` first |
| Using a reference after erasing its element | Dangling reference | Copy what you need *before* `erase` |
| Storing `std::vector` iterators | Invalidated on reallocation | Use node-based containers (`list`, `map`) |
| `spread()` on a one-sided book | `100.0 − 0.0 = 100` looks like a real spread | Return 0 (or `std::optional`) if a side is empty |

## Exercises

1. Make `add_order` match immediately on arrival, so the book can never be left crossed.
2. Add `modify_order(id, new_qty)`. Reducing qty keeps time priority; increasing it loses priority (the order moves to the back). Why do exchanges do that?
3. Change `best_bid()` to return `std::optional<double>` instead of the `0.0` sentinel. Which callers get simpler?
4. Add `depth(n)`: the top *n* levels per side as a `std::vector<std::pair<double,int>>`.
