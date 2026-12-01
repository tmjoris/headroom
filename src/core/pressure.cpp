#include "core/pressure.hpp"

namespace headroom {

Verdict classify(const ReclaimSample& s, double refault_limit_per_s, bool churn_guard, double nearly_full) {
  if (s.refault_per_s <= refault_limit_per_s) return Verdict::Calm;
  if (!churn_guard) return Verdict::RealPressure;
  bool kernel_reclaiming = s.scan_per_s > 0;
  bool nearly_out = s.usage_ratio >= nearly_full;
  return (kernel_reclaiming || nearly_out) ? Verdict::RealPressure : Verdict::Churn;
}

const char* verdict_name(Verdict v) {
  switch (v) {
    case Verdict::Calm: return "calm";
    case Verdict::RealPressure: return "pressure";
    case Verdict::Churn: return "churn";
  }
  return "?";
}

Decision decide(const Signals& s, int min_adj_some, int min_adj_full, double swap_free_low,
                bool partial_stall_alone, int min_streak) {
  if (s.psi_full) return {"psi-full", min_adj_full};
  if (s.verdict == Verdict::RealPressure && s.pressure_streak >= min_streak) return {"thrashing", min_adj_some};
  if (!s.psi_some) return {};
  if (partial_stall_alone) return {"psi-some", min_adj_some};

  bool no_swap = s.swap_free_ratio < 0;
  if (no_swap && s.usage_ratio >= 0.95) return {"psi-some-no-swap", min_adj_some};
  if (!no_swap && s.swap_free_ratio < swap_free_low) return {"psi-some-low-swap", min_adj_some};
  return {};  // a partial stall the swap can still absorb
}

}  // namespace headroom
