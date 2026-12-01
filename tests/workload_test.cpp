#include <gtest/gtest.h>

#include "core/workload.hpp"

using namespace headroom;

TEST(Workload, LruGetsNothingFromTecnosBenchmarkUnlessEverythingFits) {
  // 30 apps, 2 rounds: with room for 29 apps, LRU evicts each app just before it is needed.
  auto seq = flash_rounds(30);
  EXPECT_EQ(lru_hits(seq, 29), 0);
  EXPECT_EQ(lru_hits(seq, 30), 30);
}
