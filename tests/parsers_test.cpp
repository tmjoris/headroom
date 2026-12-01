#include <gtest/gtest.h>

#include "core/kv.hpp"
#include "core/psi.hpp"

using namespace headroom;

TEST(Parsers, ReadKernelMemoryFilesAndSurviveJunk) {
  auto kv = parse_key_values("anon 1048576\nnot a number line\nworkingset_refault_anon 12\n");
  EXPECT_EQ(kv.at("workingset_refault_anon"), 12);
  EXPECT_EQ(kv.size(), 2u);                       // junk line skipped, not fatal
  EXPECT_EQ(parse_limit("max\n"), std::nullopt);  // memory.max "max" = no limit

  auto psi = parse_psi("some avg10=1.25 avg60=0.40 avg300=0.10 total=123456\n"
                       "full avg10=0.50 avg60=0.00 avg300=0.00 total=789\n");
  ASSERT_TRUE(psi);
  EXPECT_EQ(psi->some.total_us, 123456u);
  EXPECT_EQ(psi->full->total_us, 789u);
}
