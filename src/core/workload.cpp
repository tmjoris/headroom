#include "core/workload.hpp"

#include <algorithm>
#include <cmath>
#include <list>
#include <random>

namespace headroom {

std::vector<int> flash_rounds(int apps, int rounds) {
  std::vector<int> seq;
  seq.reserve(static_cast<std::size_t>(apps * rounds));
  for (int r = 0; r < rounds; ++r)
    for (int a = 0; a < apps; ++a) seq.push_back(a);
  return seq;
}

std::vector<int> zipf_sequence(int apps, int launches, double exponent, std::uint64_t seed) {
  std::vector<double> weights(static_cast<std::size_t>(apps));
  for (int i = 0; i < apps; ++i) weights[static_cast<std::size_t>(i)] = 1.0 / std::pow(i + 1, exponent);

  // Popularity rank is shuffled so the most used app isn't always catalogue entry 0.
  std::vector<int> rank_to_app(static_cast<std::size_t>(apps));
  for (int i = 0; i < apps; ++i) rank_to_app[static_cast<std::size_t>(i)] = i;
  std::mt19937_64 rng(seed);
  std::shuffle(rank_to_app.begin(), rank_to_app.end(), rng);

  std::discrete_distribution<int> pick(weights.begin(), weights.end());
  std::vector<int> seq;
  seq.reserve(static_cast<std::size_t>(launches));
  int previous = -1;
  while (static_cast<int>(seq.size()) < launches) {
    int app = rank_to_app[static_cast<std::size_t>(pick(rng))];
    if (app == previous) continue;  // reopening the app already on screen isn't a launch
    seq.push_back(app);
    previous = app;
  }
  return seq;
}

int lru_hits(const std::vector<int>& sequence, int capacity) {
  std::list<int> recent;  // front = most recent
  int hits = 0;
  for (int app : sequence) {
    auto it = std::find(recent.begin(), recent.end(), app);
    if (it != recent.end()) {
      ++hits;
      recent.erase(it);
    } else if (static_cast<int>(recent.size()) == capacity) {
      recent.pop_back();
    }
    recent.push_front(app);
  }
  return hits;
}

}  // namespace headroom
