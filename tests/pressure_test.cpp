#include <gtest/gtest.h>

#include "core/pressure.hpp"

using namespace headroom;

TEST(Pressure, CompactionChurnIsNotMistakenForAShortage) {
  // The crDroid numbers: ~4,000 refaults/s, zero pages scanned, most memory free.
  ReclaimSample churn{.refault_per_s = 4174, .scan_per_s = 0, .usage_ratio = 0.30};
  EXPECT_EQ(classify(churn, 2000, /*churn_guard=*/true), Verdict::Churn);
  EXPECT_EQ(classify(churn, 2000, /*churn_guard=*/false), Verdict::RealPressure);  // the bug

  // Same refault rate, but the kernel is reclaiming: that is a real shortage.
  ReclaimSample real{.refault_per_s = 4174, .scan_per_s = 1200, .usage_ratio = 0.60};
  EXPECT_EQ(classify(real, 2000, true), Verdict::RealPressure);
}

TEST(Pressure, APartialStallKillsOnlyWhenSwapCannotAbsorbIt) {
  auto kills = [](Signals s, bool alone = false) { return decide(s, 900, 200, 0.10, alone).reason != nullptr; };

  EXPECT_FALSE(kills({.psi_some = true, .usage_ratio = 1.0, .swap_free_ratio = 0.60}));  // zram has room
  EXPECT_TRUE(kills({.psi_some = true, .usage_ratio = 1.0, .swap_free_ratio = 0.60}, /*alone=*/true));
  EXPECT_TRUE(kills({.psi_some = true, .usage_ratio = 1.0, .swap_free_ratio = 0.05}));   // swap nearly full
  EXPECT_TRUE(kills({.psi_some = true, .usage_ratio = 0.97, .swap_free_ratio = -1}));    // no swap at all
  EXPECT_EQ(decide({.psi_full = true}, 900, 200, 0.10, false).min_adj, 200);             // complete stall

  // Reopening a swapped-out app refaults in one burst; only sustained refaulting is thrashing.
  Signals burst{.verdict = Verdict::RealPressure, .pressure_streak = 1};
  Signals sustained{.verdict = Verdict::RealPressure, .pressure_streak = 4};
  EXPECT_EQ(decide(burst, 900, 200, 0.10, false, 4).reason, nullptr);
  EXPECT_NE(decide(sustained, 900, 200, 0.10, false, 4).reason, nullptr);
}
