#include <gtest/gtest.h>
#include <sstream>
#include "order_book.hpp"

// ── Best prices / spread ────────────────────────────────────────────────────
TEST(LOB, AddBidUpdatesBestBid) {
    OrderBook b;
    b.add_order(1, true, 100.0, 50);
    b.add_order(2, true, 101.0, 50);
    EXPECT_DOUBLE_EQ(b.best_bid(), 101.0);
}

TEST(LOB, AddAskUpdatesBestAsk) {
    OrderBook b;
    b.add_order(1, false, 105.0, 100);
    b.add_order(2, false, 103.0, 100);
    EXPECT_DOUBLE_EQ(b.best_ask(), 103.0);
}

TEST(LOB, SpreadIsCorrect) {
    OrderBook b;
    b.add_order(1, true,  99.5, 10);
    b.add_order(2, false, 100.0, 10);
    EXPECT_NEAR(b.spread(), 0.5, 1e-9);
}

TEST(LOB, EmptyBookReturnsZero) {
    OrderBook b;
    EXPECT_DOUBLE_EQ(b.best_bid(), 0.0);
    EXPECT_DOUBLE_EQ(b.best_ask(), 0.0);
}

TEST(LOB, OneSidedBookHasZeroSpread) {
    OrderBook b;
    b.add_order(1, false, 100.0, 10);   // asks only
    EXPECT_DOUBLE_EQ(b.spread(), 0.0);  // not 100.0 - 0.0
}

// ── Adding ──────────────────────────────────────────────────────────────────
TEST(LOB, DuplicateIdReturnsFalse) {
    OrderBook b;
    EXPECT_TRUE(b.add_order(1, true, 100.0, 50));
    EXPECT_FALSE(b.add_order(1, true, 100.0, 50));
}

TEST(LOB, InvalidOrdersRejected) {
    OrderBook b;
    EXPECT_FALSE(b.add_order(1, true, 100.0, 0));     // zero qty
    EXPECT_FALSE(b.add_order(2, true, 100.0, -5));    // negative qty
    EXPECT_FALSE(b.add_order(3, true, 0.0, 10));      // zero price
    EXPECT_FALSE(b.add_order(4, true, 100.005, 10));  // off the $0.01 grid
    EXPECT_EQ(b.order_count(), 0);
}

TEST(LOB, SamePriceAggregatesIntoOneLevel) {
    OrderBook b;
    b.add_order(1, true, 100.0, 50);
    b.add_order(2, true, 100.0, 70);
    EXPECT_EQ(b.bid_depth(), 1);
    EXPECT_EQ(b.volume_at(true, 100.0), 120);
}

TEST(LOB, FloatingPointPricesMapToSameLevel) {
    // 0.1 + 0.2 is 0.30000000000000004 as a double. With double map keys
    // this would create two levels; with integer ticks it's one.
    OrderBook b;
    b.add_order(1, true, 0.1 + 0.2, 10);
    b.add_order(2, true, 0.3, 10);
    EXPECT_EQ(b.bid_depth(), 1);
    EXPECT_EQ(b.volume_at(true, 0.3), 20);
}

TEST(LOB, OrdersQueueInArrivalOrder) {
    OrderBook b;
    b.add_order(10, true, 100.0, 1);
    b.add_order(20, true, 100.0, 1);
    b.add_order(30, true, 100.0, 1);
    EXPECT_EQ(b.queue_at(true, 100.0), (std::vector<int>{10, 20, 30}));
}

// ── Cancelling ──────────────────────────────────────────────────────────────
TEST(LOB, CancelRemovesOrder) {
    OrderBook b;
    b.add_order(1, true, 100.0, 50);
    EXPECT_TRUE(b.has_order(1));
    EXPECT_TRUE(b.cancel_order(1));
    EXPECT_FALSE(b.has_order(1));
}

TEST(LOB, CancelLastAtLevelRemovesLevel) {
    OrderBook b;
    b.add_order(1, true, 100.0, 50);
    b.cancel_order(1);
    EXPECT_EQ(b.bid_depth(), 0);
}

TEST(LOB, CancelMissingReturnsFalse) {
    OrderBook b;
    EXPECT_FALSE(b.cancel_order(999));
}

TEST(LOB, CancelTwiceReturnsFalse) {
    OrderBook b;
    b.add_order(1, true, 100.0, 50);
    EXPECT_TRUE(b.cancel_order(1));
    EXPECT_FALSE(b.cancel_order(1));
}

TEST(LOB, CancelFromMiddleOfQueue) {
    OrderBook b;
    b.add_order(1, true, 100.0, 10);
    b.add_order(2, true, 100.0, 20);
    b.add_order(3, true, 100.0, 30);
    b.cancel_order(2);
    EXPECT_EQ(b.queue_at(true, 100.0), (std::vector<int>{1, 3}));
    EXPECT_EQ(b.volume_at(true, 100.0), 40);
    EXPECT_EQ(b.bid_depth(), 1);   // level survives: still has orders
}

TEST(LOB, CancelledOrderNeverTrades) {
    // With std::queue<int>, a cancelled id would stay in the queue and could
    // be "matched" later. With list + iterator it's truly gone.
    OrderBook b;
    b.add_order(1, true, 100.0, 10);
    b.add_order(2, true, 100.0, 10);
    b.cancel_order(1);
    b.add_order(3, false, 100.0, 10);
    auto trades = b.match();
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].buy_id, 2);
}

TEST(LOB, CancelBestBidRevealsNextLevel) {
    OrderBook b;
    b.add_order(1, true, 99.50, 200);
    b.add_order(2, true, 99.25, 500);
    b.cancel_order(1);
    EXPECT_DOUBLE_EQ(b.best_bid(), 99.25);
}

// ── Matching ────────────────────────────────────────────────────────────────
TEST(Match, UncrossedBookProducesNoTrades) {
    OrderBook b;
    b.add_order(1, true, 99.0, 10);
    b.add_order(2, false, 100.0, 10);
    EXPECT_TRUE(b.match().empty());
    EXPECT_EQ(b.order_count(), 2);
}

TEST(Match, EqualQuantitiesFillBothCompletely) {
    OrderBook b;
    b.add_order(1, false, 100.0, 50);
    b.add_order(2, true, 100.0, 50);
    auto trades = b.match();
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].buy_id, 2);
    EXPECT_EQ(trades[0].sell_id, 1);
    EXPECT_EQ(trades[0].qty, 50);
    EXPECT_EQ(b.order_count(), 0);
    EXPECT_EQ(b.bid_depth(), 0);
    EXPECT_EQ(b.ask_depth(), 0);
}

TEST(Match, PartialFillLeavesRemainder) {
    OrderBook b;
    b.add_order(1, false, 100.0, 30);
    b.add_order(2, true, 100.0, 50);
    b.match();
    EXPECT_FALSE(b.has_order(1));
    EXPECT_EQ(b.order_qty(2), 20);
    EXPECT_EQ(b.volume_at(true, 100.0), 20);
}

TEST(Match, TradesAtRestingOrdersPrice) {
    OrderBook b;
    b.add_order(1, false, 100.0, 10);   // resting ask (maker)
    b.add_order(2, true, 101.0, 10);    // later, more aggressive bid
    auto trades = b.match();
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_DOUBLE_EQ(trades[0].price, 100.0);   // buyer gets price improvement

    OrderBook c;
    c.add_order(1, true, 101.0, 10);    // resting bid (maker)
    c.add_order(2, false, 100.0, 10);   // later sell
    EXPECT_DOUBLE_EQ(c.match()[0].price, 101.0);
}

TEST(Match, TimePriorityWithinLevel) {
    OrderBook b;
    b.add_order(1, false, 100.0, 10);   // first in queue
    b.add_order(2, false, 100.0, 10);
    b.add_order(3, true, 100.0, 10);
    auto trades = b.match();
    ASSERT_EQ(trades.size(), 1u);
    EXPECT_EQ(trades[0].sell_id, 1);
    EXPECT_TRUE(b.has_order(2));
}

TEST(Match, SweepsMultipleLevels) {
    OrderBook b;
    b.add_order(1, false, 100.00, 300);
    b.add_order(2, false, 100.25, 150);
    b.add_order(3, false, 100.50, 100);
    b.add_order(4, true, 100.25, 400);   // crosses two levels
    auto trades = b.match();
    ASSERT_EQ(trades.size(), 2u);
    EXPECT_EQ(trades[0].qty, 300);  EXPECT_DOUBLE_EQ(trades[0].price, 100.00);
    EXPECT_EQ(trades[1].qty, 100);  EXPECT_DOUBLE_EQ(trades[1].price, 100.25);
    EXPECT_FALSE(b.has_order(4));
    EXPECT_EQ(b.order_qty(2), 50);
    EXPECT_DOUBLE_EQ(b.best_ask(), 100.25);
    EXPECT_DOUBLE_EQ(b.best_bid(), 0.0);   // aggressive buy fully filled
}

TEST(Match, BookIsUncrossedAfterMatch) {
    OrderBook b;
    b.add_order(1, true, 101.0, 100);
    b.add_order(2, true, 100.5, 100);
    b.add_order(3, false, 100.0, 150);
    b.add_order(4, false, 100.75, 100);
    b.match();
    EXPECT_LT(b.best_bid(), b.best_ask());
}

// ── Printing ────────────────────────────────────────────────────────────────
TEST(Print, LadderOrder) {
    OrderBook b{"AAPL"};
    b.add_order(1, true,   99.50, 200);
    b.add_order(2, true,   99.25, 500);
    b.add_order(3, false, 100.00, 300);
    b.add_order(4, false, 100.25, 150);

    std::ostringstream out;   // print into a string instead of the console
    b.print_book(out);
    const std::string s = out.str();

    // Asks high→low, then bids high→low: each appears after the previous.
    const auto p1 = s.find("100.25"), p2 = s.find("100.00"),
               p3 = s.find("99.50"),  p4 = s.find("99.25");
    ASSERT_NE(p4, std::string::npos);
    EXPECT_LT(p1, p2);
    EXPECT_LT(p2, p3);
    EXPECT_LT(p3, p4);
    EXPECT_NE(s.find("AAPL"), std::string::npos);
}

TEST(Print, DoesNotChangeStreamFormatting) {
    OrderBook b;
    b.add_order(1, true, 99.5, 1);
    std::ostringstream out;
    b.print_book(out);
    out.str("");
    out << 1.5;
    EXPECT_EQ(out.str(), "1.5");   // not "1.50": print_book restored the flags
}
