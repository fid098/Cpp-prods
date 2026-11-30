# 01 — Limit Order Book

> Phase 4 · STL | C++23 | Price-time priority order book with `std::map`

## What You'll Build

A **limit order book (LOB)** — the core data structure of every exchange. Bids and asks are stored in sorted price levels; the best bid is the highest price and the best ask is the lowest.

```
=== Limit Order Book ===
ADD BID  AAPL   99.50  qty=200  id=1
ADD BID  AAPL   99.25  qty=500  id=2
ADD ASK  AAPL  100.00  qty=300  id=3
ADD ASK  AAPL  100.25  qty=150  id=4

Order Book — AAPL
  ASKS:
     100.25    150
     100.00    300
  --------
  BIDS:
      99.50    200
      99.25    500

Best bid: 99.50  Best ask: 100.00  Spread: 0.50

Two more bids join the 99.50 level behind order 1:
ADD BID  AAPL   99.50  qty=100  id=5
ADD BID  AAPL   99.50  qty=300  id=6
  queue at 99.50 (front first): 1 5 6  total=600
Cancel order 5 (middle of the queue):
  queue at 99.50 (front first): 1 6  total=500

99.01 + 0.09 = 99.10000000000000853   (== 99.10? NO)
ADD BID  AAPL   99.10  qty=50  id=7
ADD BID  AAPL   99.10  qty=25  id=8
  bid levels: 3  volume at 99.10: 75  -> both orders share ONE level (keys are integer ticks)
Off-grid price 99.255 (not a whole cent):
ADD BID  AAPL  99.255  qty=10  id=10  -> REJECTED

Aggressive BUY 400 @ 100.25 arrives — book is now crossed:
ADD BID  AAPL  100.25  qty=400  id=9
  TRADE  buy=9 sell=3  300 @ 100.00
  TRADE  buy=9 sell=4  100 @ 100.25
  order 9 remaining qty: 0  (order 4 still live: yes)

Order Book — AAPL
  ASKS:
     100.25     50
  --------
  BIDS:
      99.50    500
      99.25    500
      99.10     75

Best bid: 99.50  Best ask: 100.25  Spread: 0.75
```

## Learning Objectives

- Use `std::map<Ticks, PriceLevel>` for sorted price levels (integer ticks, not `double` keys)
- Use `std::unordered_map<int, Locator>` for O(1) order lookup by ID
- Use `std::list` + stored iterators for O(1) cancel from the middle of a queue
- Understand map iterators: `begin()`, `end()`, `rbegin()`, `rend()`
- Implement add, cancel, and match operations
- Understand the difference between `map` (sorted) and `unordered_map` (O(1) lookup)

## Requirements

1. `add_order(id, side, price, qty)` — inserts at the right price level
2. `cancel_order(id)` — removes by ID in O(1) using the lookup map
3. `best_bid()` / `best_ask()` — return the best prices
4. `spread()` — `best_ask - best_bid`
5. `match()` — if best bid >= best ask, execute a trade and remove filled qty
6. `print_book()` — ladder view: asks (high→low) on top, then bids (high→low), so best bid and best ask meet in the middle

## Key Resources

| Concept | Link |
|---------|------|
| std::map | https://en.cppreference.com/w/cpp/container/map |
| std::unordered_map | https://en.cppreference.com/w/cpp/container/unordered_map |
| Map iterators (rbegin/rend) | https://en.cppreference.com/w/cpp/container/map/rbegin |
| std::list | https://en.cppreference.com/w/cpp/container/list |
| Iterator invalidation | https://en.cppreference.com/w/cpp/container#Iterator_invalidation |
