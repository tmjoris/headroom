#include <gtest/gtest.h>

#include <vector>

#include "core/policy.hpp"

using namespace headroom;

TEST(Policy, EachPolicyPicksItsVictimAndNeverTheForeground) {
  //                            app             adj  last_seq launches rss
  std::vector<Candidate> apps = {{"foreground", 0, 10, 3, 100},
                                 {"previous", 700, 9, 1, 100},
                                 {"cached-old-big", 950, 2, 1, 900},
                                 {"cached-old-favourite", 920, 3, 6, 100},
                                 {"cached-new", 905, 8, 1, 200}};
  auto victim = [&](int min_adj, Policy p) { return apps[*choose_victim(apps, min_adj, p)].app; };

  EXPECT_EQ(victim(900, Policy::Lru), "cached-old-big");       // oldest
  EXPECT_EQ(victim(900, Policy::Heaviest), "cached-old-big");  // biggest
  EXPECT_EQ(victim(900, Policy::Mru), "cached-new");           // most recently cached
  EXPECT_EQ(victim(200, Policy::Mru), "cached-new");           // cached apps go before "previous"

  std::vector<Candidate> two = {apps[3], apps[4]};
  EXPECT_EQ(two[*choose_victim(two, 900, Policy::Frequency)].app, "cached-new");  // favourite spared

  std::vector<Candidate> only_fg = {apps[0]};
  EXPECT_FALSE(choose_victim(only_fg, 1, Policy::Lru));
}
