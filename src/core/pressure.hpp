#pragma once

namespace headroom {

// Rates measured over one sampling interval, from the cgroup's memory.stat.
struct ReclaimSample {
  double refault_per_s = 0;  // workingset_refault_anon: pages pulled back in that were swapped out
  double scan_per_s = 0;     // pgscan: pages the kernel examined while looking for memory to free
  double usage_ratio = 0;    // memory.current / memory.max
};

enum class Verdict {
  Calm,          // nothing to do
  RealPressure,  // memory is genuinely short: kill something
  Churn,         // lots of refaults but no shortage: compaction pushed pages out and apps pulled
                 // them straight back. Killing here frees nothing useful.
};

// High refaults alone are not proof of a shortage. On a real Android build (crDroid, 2026),
// cached-app compaction paged apps into zram on an idle phone, background wake-ups refaulted
// them, and lmkd read that loop as thrashing, killing apps with 7 GB free. The guard asks for
// corroboration: the kernel must be scanning for memory, or the cgroup must be nearly full.
Verdict classify(const ReclaimSample& s, double refault_limit_per_s, bool churn_guard,
                 double nearly_full = 0.95);

const char* verdict_name(Verdict v);

// Everything the killer knows at one moment.
struct Signals {
  bool psi_some = false;          // partial stall threshold crossed
  bool psi_full = false;          // complete stall threshold crossed
  Verdict verdict = Verdict::Calm;
  int pressure_streak = 0;        // consecutive samples judged RealPressure, this one included
  double usage_ratio = 0;         // memory.current / memory.max
  double swap_free_ratio = -1;    // share of swap still free; -1 = no swap at all
};

struct Decision {
  const char* reason = nullptr;   // nullptr = don't kill
  int min_adj = 0;                // least important app that may be killed
};

// When to kill, in the spirit of Android 11+ lmkd. A complete stall is always enough. Thrashing
// must be sustained for min_streak samples: reopening one swapped-out app refaults tens of
// thousands of pages in a single burst, which is a warm relaunch working as intended, not thrashing.
// A partial stall alone is not enough when there is swap to absorb it: swapping to
// compressed RAM stalls tasks briefly by design, and killing on every such stall throws away apps
// the compressed RAM could have kept. So a partial stall kills only if swap is nearly used up, or
// if there is no swap and the cgroup is nearly full.
// With partial_stall_alone=true it kills on any partial stall (the naive rule, kept to compare).
Decision decide(const Signals& s, int min_adj_some, int min_adj_full, double swap_free_low,
                bool partial_stall_alone, int min_streak = 1);

}  // namespace headroom
