#include "core/config.hpp"

#include <algorithm>
#include <charconv>
#include <string>

namespace headroom {

namespace {

bool to_int(std::string_view s, int& out) {
  auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc{} && ptr == s.data() + s.size();
}

bool to_double(std::string_view s, double& out) {
  auto [ptr, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc{} && ptr == s.data() + s.size();
}

void clamp_into(int& value, int lo, int hi, std::string_view name, std::vector<std::string>& warnings) {
  int clamped = std::clamp(value, lo, hi);
  if (clamped != value) {
    warnings.push_back(std::string(name) + "=" + std::to_string(value) + " is outside [" +
                       std::to_string(lo) + ", " + std::to_string(hi) + "]; using " +
                       std::to_string(clamped));
    value = clamped;
  }
}

}  // namespace

ConfigResult load_config(const std::vector<std::string_view>& settings) {
  ConfigResult r;
  auto& c = r.config;

  for (auto s : settings) {
    auto eq = s.find('=');
    if (eq == std::string_view::npos) {
      r.warnings.push_back("ignored '" + std::string(s) + "': expected key=value");
      continue;
    }
    auto key = s.substr(0, eq);
    auto val = s.substr(eq + 1);
    bool ok = true;
    if (key == "psi_window_ms") ok = to_int(val, c.psi_window_ms);
    else if (key == "psi_some_ms") ok = to_int(val, c.psi_some_ms);
    else if (key == "psi_full_ms") ok = to_int(val, c.psi_full_ms);
    else if (key == "min_adj_some") ok = to_int(val, c.min_adj_some);
    else if (key == "min_adj_full") ok = to_int(val, c.min_adj_full);
    else if (key == "refault_limit_per_s") ok = to_double(val, c.refault_limit_per_s);
    else if (key == "churn_guard") c.churn_guard = (val == "1" || val == "true" || val == "on");
    else if (key == "thrash_samples") ok = to_int(val, c.thrash_samples);
    else if (key == "swap_free_low_pct") ok = to_int(val, c.swap_free_low_pct);
    else if (key == "partial_stall_alone") c.partial_stall_alone = (val == "1" || val == "true" || val == "on");
    else if (key == "kill_timeout_ms") ok = to_int(val, c.kill_timeout_ms);
    else if (key == "sample_ms") ok = to_int(val, c.sample_ms);
    else if (key == "policy") {
      auto p = parse_policy(val);
      if (p) c.policy = *p;
      else ok = false;
    } else {
      r.warnings.push_back("ignored unknown setting '" + std::string(key) + "'");
      continue;
    }
    if (!ok) r.warnings.push_back("ignored '" + std::string(s) + "': bad value");
  }

  // The kernel only accepts PSI windows of 500 ms to 10 s, and rejects a stall threshold
  // longer than its window (psi_trigger_create returns EINVAL). Clamp rather than crash.
  clamp_into(c.psi_window_ms, 500, 10'000, "psi_window_ms", r.warnings);
  clamp_into(c.psi_some_ms, 1, c.psi_window_ms, "psi_some_ms", r.warnings);
  clamp_into(c.psi_full_ms, 1, c.psi_window_ms, "psi_full_ms", r.warnings);

  // Never allow killing the foreground app (adj 0); keep the "full" level at least as broad
  // as the "some" level.
  clamp_into(c.min_adj_some, 1, 1000, "min_adj_some", r.warnings);
  clamp_into(c.min_adj_full, 1, c.min_adj_some, "min_adj_full", r.warnings);

  clamp_into(c.thrash_samples, 1, 100, "thrash_samples", r.warnings);
  clamp_into(c.swap_free_low_pct, 0, 100, "swap_free_low_pct", r.warnings);
  clamp_into(c.kill_timeout_ms, 0, 10'000, "kill_timeout_ms", r.warnings);
  clamp_into(c.sample_ms, 50, 5'000, "sample_ms", r.warnings);
  if (!(c.refault_limit_per_s > 0)) {
    r.warnings.push_back("refault_limit_per_s must be positive; using 2000");
    c.refault_limit_per_s = 2000;
  }
  return r;
}

}  // namespace headroom
