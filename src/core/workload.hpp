#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

namespace headroom {

// Tecno's published test: open 30 apps one after another, then all 30 again.
// Returns app indices in launch order: 0..n-1, then 0..n-1.
std::vector<int> flash_rounds(int apps, int rounds = 2);

// A more realistic day: a few apps used constantly, most rarely (Zipf popularity, as app usage
// studies find). Deterministic for a given seed so runs can be compared.
std::vector<int> zipf_sequence(int apps, int launches, double exponent, std::uint64_t seed);

// Counts, for a launch sequence, how many relaunches a perfect memory of `capacity` apps could
// serve hot under LRU. Used to sanity-check the benchmark: on the 30x2 pattern LRU gets zero
// whenever capacity < apps, because each app is evicted just before it is needed again.
int lru_hits(const std::vector<int>& sequence, int capacity);

}  // namespace headroom
