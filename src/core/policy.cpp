#include "core/policy.hpp"

namespace headroom {

namespace {
constexpr int kCachedMinAdj = 900;

int bucket(int adj) { return adj >= kCachedMinAdj ? kCachedMinAdj : adj; }

// True if a should be killed before b. Only called for apps in the same bucket.
bool kill_first(const Candidate& a, const Candidate& b, Policy policy) {
  switch (policy) {
    case Policy::Lru:
      return a.last_seq < b.last_seq;
    case Policy::Heaviest:
      return a.rss_bytes != b.rss_bytes ? a.rss_bytes > b.rss_bytes : a.last_seq < b.last_seq;
    case Policy::Frequency:
      return a.launches != b.launches ? a.launches < b.launches : a.last_seq < b.last_seq;
    case Policy::Mru:
      return a.last_seq > b.last_seq;
  }
  return false;
}
}  // namespace

std::optional<Policy> parse_policy(std::string_view name) {
  if (name == "lru") return Policy::Lru;
  if (name == "heaviest") return Policy::Heaviest;
  if (name == "frequency") return Policy::Frequency;
  if (name == "mru") return Policy::Mru;
  return std::nullopt;
}

std::string_view policy_name(Policy p) {
  switch (p) {
    case Policy::Lru: return "lru";
    case Policy::Heaviest: return "heaviest";
    case Policy::Frequency: return "frequency";
    case Policy::Mru: return "mru";
  }
  return "?";
}

std::optional<std::size_t> choose_victim(std::span<const Candidate> candidates, int min_adj, Policy policy) {
  std::optional<std::size_t> best;
  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const auto& c = candidates[i];
    if (c.adj < min_adj) continue;
    if (!best) {
      best = i;
      continue;
    }
    const auto& b = candidates[*best];
    // Least important group first; inside a group, the policy decides.
    if (bucket(c.adj) != bucket(b.adj)) {
      if (bucket(c.adj) > bucket(b.adj)) best = i;
    } else if (kill_first(c, b, policy)) {
      best = i;
    }
  }
  return best;
}

}  // namespace headroom
