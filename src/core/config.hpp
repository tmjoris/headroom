#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "core/policy.hpp"

namespace headroom {

struct KillerConfig {
  // PSI triggers: wake up when tasks have been stalled on memory for this long within one window.
  int psi_window_ms = 1000;
  int psi_some_ms = 150;   // partial stall: start reclaiming cached apps
  int psi_full_ms = 700;   // complete stall: anything but the foreground app is fair game

  int min_adj_some = 900;  // only cached apps (Android's CACHED_APP_MIN_ADJ)
  int min_adj_full = 200;  // down to perceptible apps; never the foreground (0)

  // Thrashing rule: refaults per second above this count as pressure.
  double refault_limit_per_s = 2000;
  // Guard: only believe a high refault rate if the kernel is actually reclaiming or memory is
  // nearly full. Without it, compaction churn on an idle phone looks like thrashing.
  bool churn_guard = true;
  // ...and the rate must stay high for this many samples in a row (4 x 250 ms = 1 s).
  int thrash_samples = 4;

  // A partial stall only justifies a kill when swap is nearly used up (Android's low-RAM default
  // for ro.lmk.swap_free_low_percentage is 10%), unless partial_stall_alone is set.
  int swap_free_low_pct = 10;
  bool partial_stall_alone = false;

  int kill_timeout_ms = 300;  // wait this long after a kill for memory to come back
  int sample_ms = 250;        // how often to sample memory.stat for the thrashing rule
  Policy policy = Policy::Lru;
};

struct ConfigResult {
  KillerConfig config;
  std::vector<std::string> warnings;  // one per value that had to be changed
};

// Applies "key=value" settings on top of the defaults, then forces every value into a range
// the kernel and this daemon can work with. It never fails: an out-of-range value is clamped
// and reported, because a low-memory killer that refuses to start takes the whole phone with it.
ConfigResult load_config(const std::vector<std::string_view>& settings);

}  // namespace headroom
