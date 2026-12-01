#include <gtest/gtest.h>

#include "core/config.hpp"

using namespace headroom;

TEST(Config, OutOfRangeValuesAreClampedNeverFatal) {
  // The crDroid failure: psi_complete_stall_ms=1500 with a 1000 ms window made the kernel reject
  // the trigger, lmkd exited on every restart, and the framework froze. Here it is clamped.
  auto r = load_config({"psi_full_ms=1500", "min_adj_full=0", "psi_some_ms=fast"});
  EXPECT_EQ(r.config.psi_full_ms, 1000);
  EXPECT_GE(r.config.min_adj_full, 1);  // the foreground app (adj 0) can never become killable
  EXPECT_EQ(r.config.psi_some_ms, 150); // unreadable value ignored, default kept
  EXPECT_EQ(r.warnings.size(), 3u);     // and every change is reported
}
