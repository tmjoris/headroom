#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace headroom {

// One running app the killer could reclaim.
struct Candidate {
  std::string app;
  int adj = 0;                 // Android-style importance: 0 foreground ... 999 least important cached
  std::uint64_t last_seq = 0;  // launch number when the user last opened it (higher = more recent)
  std::uint32_t launches = 0;  // how many times the user has opened it so far
  std::uint64_t rss_bytes = 0; // memory it holds right now
};

// How to choose among apps of equal importance. Cached apps (adj >= 900) are treated as one
// group so the policy, not the order they were cached in, decides.
enum class Policy {
  Lru,        // least recently used first (what stock Android does)
  Heaviest,   // biggest first: frees the most memory per kill
  Frequency,  // least often used first, oldest breaking ties
  Mru,        // most recently backgrounded first: keeps a stable set alive
};

std::optional<Policy> parse_policy(std::string_view name);
std::string_view policy_name(Policy p);

// Returns the index of the app to kill, or nullopt if no app is at or above min_adj.
std::optional<std::size_t> choose_victim(std::span<const Candidate> candidates, int min_adj, Policy policy);

}  // namespace headroom
