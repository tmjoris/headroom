// headroomd: a small low-memory killer in the style of Android's lmkd.
//
//   headroomd <apps-cgroup> <meta-dir> <log-file> [key=value ...]
//
// It registers kernel PSI triggers on the apps cgroup, so the kernel wakes it when apps have
// been stalled on memory for too long. It also samples memory.stat to apply a thrashing rule.
// When it decides memory is short, it picks one app with the configured policy and kills its
// whole cgroup. Every decision is written to the log as one JSON line.
//
// The driver (flashbench) writes each app's importance to <meta-dir>/<app>:
//   "<adj> <last_seq> <launches>"
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "core/config.hpp"
#include "core/kv.hpp"
#include "core/policy.hpp"
#include "core/pressure.hpp"
#include "sys/cgroup.hpp"

using namespace headroom;
using Clock = std::chrono::steady_clock;

namespace {

volatile std::sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

// Opens a PSI trigger: the kernel signals POLLPRI when tasks in the cgroup have stalled for
// stall_ms within any window_ms. Returns -1 (and the daemon carries on without it) on failure.
int open_trigger(const sys::fs::path& pressure_file, const char* kind, int stall_ms, int window_ms) {
  int fd = open(pressure_file.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return -1;
  std::string spec = std::string(kind) + " " + std::to_string(stall_ms * 1000) + " " + std::to_string(window_ms * 1000);
  if (write(fd, spec.c_str(), spec.size() + 1) < 0) {
    close(fd);
    return -1;
  }
  return fd;
}

// Share of swap still usable, or -1 if the apps have no swap. Takes the tighter of /proc/meminfo
// and zram's own memory cap: a zram device can report plenty of free swap while the RAM it may use
// for compressed pages is already full, and then every swap-out fails.
double swap_free_ratio(const sys::Cgroup& apps) {
  auto swap_max = parse_limit(sys::read_file(apps.path() / "memory.swap.max").value_or("max"));
  if (swap_max && *swap_max == 0) return -1;  // swap switched off for these apps

  // /proc/meminfo lines look like "SwapTotal:  2097148 kB".
  std::string meminfo = sys::read_file("/proc/meminfo").value_or("");
  auto kb = [&](const char* key) {
    auto at = meminfo.find(key);
    return at == std::string::npos ? 0.0 : std::atof(meminfo.c_str() + at + std::strlen(key));
  };
  double total = kb("SwapTotal:");
  if (total <= 0) return -1;
  double ratio = kb("SwapFree:") / total;

  // mm_stat: orig_data_size compr_data_size mem_used_total mem_limit ...
  if (auto mm = sys::read_file("/sys/block/zram0/mm_stat")) {
    unsigned long long orig = 0, compr = 0, used = 0, limit = 0;
    if (std::sscanf(mm->c_str(), "%llu %llu %llu %llu", &orig, &compr, &used, &limit) == 4 && limit > 0)
      ratio = std::min(ratio, 1.0 - static_cast<double>(used) / static_cast<double>(limit));
  }
  return std::max(ratio, 0.0);
}

std::vector<Candidate> load_candidates(const sys::Cgroup& apps, const sys::fs::path& meta) {
  std::vector<Candidate> out;
  for (auto& app : apps.children()) {
    if (!app.populated()) continue;
    Candidate c;
    c.app = app.name();
    c.adj = 999;  // unknown apps are the first to go
    if (auto text = sys::read_file(meta / c.app)) {
      std::sscanf(text->c_str(), "%d %lu %u", &c.adj, &c.last_seq, &c.launches);
    }
    c.rss_bytes = static_cast<std::uint64_t>(app.memory_current());
    out.push_back(std::move(c));
  }
  return out;
}

class Log {
 public:
  explicit Log(const std::string& path) : out_(path, std::ios::app) {}
  void line(const std::string& json) {
    out_ << json << '\n';
    out_.flush();
  }

 private:
  std::ofstream out_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr, "usage: headroomd <apps-cgroup> <meta-dir> <log-file> [key=value ...]\n");
    return 2;
  }
  sys::Cgroup apps(argv[1]);
  sys::fs::path meta = argv[2];
  Log log(argv[3]);

  std::vector<std::string_view> settings(argv + 4, argv + argc);
  auto [cfg, warnings] = load_config(settings);
  for (auto& w : warnings) {
    std::fprintf(stderr, "headroomd: warning: %s\n", w.c_str());
    log.line(R"({"event":"config-warning","detail":")" + w + "\"}");
  }

  std::signal(SIGTERM, on_signal);
  std::signal(SIGINT, on_signal);

  auto pressure = apps.path() / "memory.pressure";
  int some_fd = open_trigger(pressure, "some", cfg.psi_some_ms, cfg.psi_window_ms);
  int full_fd = open_trigger(pressure, "full", cfg.psi_full_ms, cfg.psi_window_ms);
  if (some_fd < 0 || full_fd < 0)
    log.line(R"({"event":"psi-unavailable","detail":"continuing with the thrashing rule only"})");

  char started[256];
  std::snprintf(started, sizeof started,
                R"({"event":"start","policy":"%s","psi_some_ms":%d,"psi_full_ms":%d,"churn_guard":%s,"partial_stall_alone":%s,"refault_limit":%.0f})",
                std::string(policy_name(cfg.policy)).c_str(), cfg.psi_some_ms, cfg.psi_full_ms,
                cfg.churn_guard ? "true" : "false", cfg.partial_stall_alone ? "true" : "false",
                cfg.refault_limit_per_s);
  log.line(started);

  const auto t0 = Clock::now();
  auto last_kill = t0 - std::chrono::hours(1);
  auto last_sample = Clock::now();
  auto last_churn_log = t0 - std::chrono::hours(1);
  auto stat = apps.memory_stat();
  ReclaimSample sample;
  int streak = 0;  // consecutive samples that looked like real pressure

  while (!g_stop) {
    pollfd fds[2] = {{some_fd, POLLPRI, 0}, {full_fd, POLLPRI, 0}};
    int n = poll(fds, 2, cfg.sample_ms);
    if (n < 0 && errno != EINTR) break;
    bool psi_some = fds[0].revents & POLLPRI;
    bool psi_full = fds[1].revents & POLLPRI;
    if ((fds[0].revents | fds[1].revents) & POLLERR) break;  // the cgroup went away

    // Sample reclaim activity for the thrashing rule.
    auto now = Clock::now();
    double dt = ms(now - last_sample) / 1000.0;
    bool sampled_now = dt * 1000 >= cfg.sample_ms;
    if (sampled_now) {
      auto next = apps.memory_stat();
      auto rate = [&](const char* key) { return (next[key] - stat[key]) / dt; };
      sample.refault_per_s = rate("workingset_refault_anon");
      sample.scan_per_s = rate("pgscan");
      auto max = apps.memory_max();
      sample.usage_ratio = max ? static_cast<double>(apps.memory_current()) / static_cast<double>(*max) : 0.0;
      stat = std::move(next);
      last_sample = now;
    }
    Verdict verdict = classify(sample, cfg.refault_limit_per_s, cfg.churn_guard);
    if (sampled_now) streak = verdict == Verdict::RealPressure ? streak + 1 : 0;
    double swap_free = (psi_some || psi_full) ? swap_free_ratio(apps) : -1;
    Decision decision = decide({.psi_some = psi_some, .psi_full = psi_full, .verdict = verdict,
                                .pressure_streak = streak, .usage_ratio = sample.usage_ratio,
                                .swap_free_ratio = swap_free},
                               cfg.min_adj_some, cfg.min_adj_full, cfg.swap_free_low_pct / 100.0,
                               cfg.partial_stall_alone, cfg.thrash_samples);
    const char* reason = decision.reason;
    int min_adj = decision.min_adj;

    if (!reason) {
      if (verdict == Verdict::Churn && now - last_churn_log > std::chrono::seconds(1)) {
        char buf[200];
        std::snprintf(buf, sizeof buf, R"({"event":"churn-ignored","t_ms":%.0f,"refault_per_s":%.0f,"usage":%.2f})",
                      ms(now - t0), sample.refault_per_s, sample.usage_ratio);
        log.line(buf);
        last_churn_log = now;
      }
      continue;
    }
    if (ms(now - last_kill) < cfg.kill_timeout_ms) continue;  // let the last kill take effect

    auto candidates = load_candidates(apps, meta);
    auto victim = choose_victim(candidates, min_adj, cfg.policy);
    if (!victim) continue;
    const auto& v = candidates[*victim];
    sys::Cgroup(apps.path() / v.app).kill_all();
    last_kill = now;

    char buf[400];
    std::snprintf(buf, sizeof buf,
                  R"({"event":"kill","t_ms":%.0f,"app":"%s","reason":"%s","adj":%d,"rss_mb":%.0f,"usage":%.2f,"refault_per_s":%.0f,"scan_per_s":%.0f})",
                  ms(now - t0), v.app.c_str(), reason, v.adj, v.rss_bytes / 1048576.0, sample.usage_ratio,
                  sample.refault_per_s, sample.scan_per_s);
    log.line(buf);
  }

  log.line(R"({"event":"stop"})");
  if (some_fd >= 0) close(some_fd);
  if (full_fd >= 0) close(full_fd);
  return 0;
}
