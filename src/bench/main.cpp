// flashbench: replays a sequence of app launches against a memory budget and reports, for every
// relaunch, whether the app came back hot (still in RAM), warm (alive but partly swapped out) or
// cold (it had been killed and had to start again).
//
//   flashbench --apps-cgroup DIR --meta DIR --appsim PATH --out FILE
//              [--workload flash30|zipf] [--launches N] [--seed N] [--scale F]
//              [--budget-mb N] [--swap-mb N] [--dwell-ms N] [--wake-pct F] [--pageout-bg]
//
// "flash30" is Tecno's published App Flash Launch test: 30 apps opened in turn, then all 30 again.
// "zipf" is a more realistic day where a few apps are used constantly and most rarely.
#include <fcntl.h>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "core/catalog.hpp"
#include "core/workload.hpp"
#include "sys/cgroup.hpp"

using namespace headroom;
using Clock = std::chrono::steady_clock;

namespace {

struct Options {
  std::string apps_cgroup, meta, appsim, out;
  std::string workload = "flash30";
  int launches = 150;
  std::uint64_t seed = 42;
  double scale = 1.0;
  std::optional<int> budget_mb, swap_mb;
  int dwell_ms = 300;
  double wake_pct = 2.0;
  bool pageout_bg = false;
};

Options parse_args(int argc, char** argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) {
        std::fprintf(stderr, "flashbench: %s needs a value\n", a.c_str());
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--apps-cgroup") o.apps_cgroup = next();
    else if (a == "--meta") o.meta = next();
    else if (a == "--appsim") o.appsim = next();
    else if (a == "--out") o.out = next();
    else if (a == "--workload") o.workload = next();
    else if (a == "--launches") o.launches = std::stoi(next());
    else if (a == "--seed") o.seed = std::stoull(next());
    else if (a == "--scale") o.scale = std::stod(next());
    else if (a == "--budget-mb") o.budget_mb = std::stoi(next());
    else if (a == "--swap-mb") o.swap_mb = std::stoi(next());
    else if (a == "--dwell-ms") o.dwell_ms = std::stoi(next());
    else if (a == "--wake-pct") o.wake_pct = std::stod(next());
    else if (a == "--pageout-bg") o.pageout_bg = true;
    else {
      std::fprintf(stderr, "flashbench: unknown option %s\n", a.c_str());
      std::exit(2);
    }
  }
  if (o.apps_cgroup.empty() || o.meta.empty() || o.appsim.empty() || o.out.empty()) {
    std::fprintf(stderr, "flashbench: --apps-cgroup, --meta, --appsim and --out are required\n");
    std::exit(2);
  }
  return o;
}

double ms_since(Clock::time_point t0) { return std::chrono::duration<double, std::milli>(Clock::now() - t0).count(); }

// Mirrors the importance into the kernel's own OOM score, as Android's lmkd does, so that if the
// kernel's last-resort OOM killer fires first it also takes the least important app.
void set_oom_adj(pid_t pid, int adj) {
  if (pid > 0) sys::write_file("/proc/" + std::to_string(pid) + "/oom_score_adj", std::to_string(adj));
}

// One running synthetic app: its process, pipes and cgroup.
struct App {
  AppProfile profile;
  int heap_mb = 0;
  sys::Cgroup cg{""};
  pid_t pid = -1;
  int to_app = -1, from_app = -1;
  std::string pending;  // bytes read from the app but not yet consumed

  bool alive() {
    if (pid <= 0) return false;
    int status;
    if (waitpid(pid, &status, WNOHANG) == pid) {
      close_pipes();
      pid = -1;
      return false;
    }
    return true;
  }

  void close_pipes() {
    if (to_app >= 0) close(to_app);
    if (from_app >= 0) close(from_app);
    to_app = from_app = -1;
    pending.clear();
  }

  // Waits for one reply line. Returns nullopt if the app died or took too long.
  std::optional<std::string> reply(int timeout_ms = 60'000) {
    auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (true) {
      auto nl = pending.find('\n');
      if (nl != std::string::npos) {
        auto line = pending.substr(0, nl);
        pending.erase(0, nl + 1);
        return line;
      }
      int left = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count());
      if (left <= 0) return std::nullopt;
      pollfd p{from_app, POLLIN, 0};
      if (poll(&p, 1, left) <= 0) return std::nullopt;
      char buf[256];
      ssize_t n = read(from_app, buf, sizeof buf);
      if (n <= 0) return std::nullopt;  // EOF: the app was killed
      pending.append(buf, static_cast<std::size_t>(n));
    }
  }

  bool send(const std::string& cmd) {
    std::string line = cmd + "\n";
    return to_app >= 0 && write(to_app, line.data(), line.size()) == static_cast<ssize_t>(line.size());
  }

  // Asks the app to do something and waits for "ok". False means the app is gone.
  bool command(const std::string& cmd) {
    if (!send(cmd)) return false;
    auto r = reply();
    return r && r->rfind("ok", 0) == 0;
  }

  bool spawn(const std::string& appsim, std::uint64_t seed) {
    int in[2], out[2];
    if (pipe2(in, O_CLOEXEC) || pipe2(out, O_CLOEXEC)) return false;
    pid_t child = fork();
    if (child == 0) {
      // Join the app's cgroup before allocating anything, so every byte is charged to it, and
      // start as foreground: the app being opened is the last one the kernel should pick.
      cg.add_process(getpid());
      set_oom_adj(getpid(), 0);
      dup2(in[0], STDIN_FILENO);
      dup2(out[1], STDOUT_FILENO);
      std::string mb = std::to_string(heap_mb), frac = std::to_string(profile.random_fraction), s = std::to_string(seed);
      execl(appsim.c_str(), "appsim", mb.c_str(), frac.c_str(), s.c_str(), static_cast<char*>(nullptr));
      _exit(127);
    }
    close(in[0]);
    close(out[1]);
    pid = child;
    to_app = in[1];
    from_app = out[0];
    auto ready = reply(120'000);
    if (!ready || ready->rfind("ready", 0) != 0) {
      alive();
      return false;
    }
    return true;
  }

  void stop() {
    if (pid > 0) {
      cg.kill_all();
      waitpid(pid, nullptr, 0);
      pid = -1;
    }
    close_pipes();
  }
};

double percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  auto idx = static_cast<std::size_t>(p / 100.0 * static_cast<double>(v.size() - 1) + 0.5);
  return v[std::min(idx, v.size() - 1)];
}

// Writes "<adj> <last_seq> <launches>" atomically, so headroomd never reads half a file.
void write_meta(const sys::fs::path& dir, const std::string& app, int adj, std::uint64_t last_seq, unsigned launches) {
  auto tmp = dir / (app + ".tmp");
  sys::write_file(tmp, std::to_string(adj) + " " + std::to_string(last_seq) + " " + std::to_string(launches) + "\n");
  std::error_code ec;
  sys::fs::rename(tmp, dir / app, ec);
}

}  // namespace

int main(int argc, char** argv) {
  auto opt = parse_args(argc, argv);
  std::signal(SIGPIPE, SIG_IGN);  // writing to a killed app must not kill the benchmark

  sys::Cgroup apps_cg(opt.apps_cgroup);
  if (!apps_cg.create() || !apps_cg.enable_memory_controller()) {
    std::fprintf(stderr, "flashbench: cannot set up %s (run as root, cgroup v2)\n", opt.apps_cgroup.c_str());
    return 1;
  }
  if (opt.budget_mb) apps_cg.set("memory.max", std::to_string(static_cast<long long>(*opt.budget_mb) << 20));
  if (opt.swap_mb) apps_cg.set("memory.swap.max", std::to_string(static_cast<long long>(*opt.swap_mb) << 20));
  sys::fs::create_directories(opt.meta);
  const auto kernel_kills_before = apps_cg.memory_events()["oom_kill"];

  const auto& profiles = catalog();
  std::vector<App> apps(profiles.size());
  for (std::size_t i = 0; i < apps.size(); ++i) {
    apps[i].profile = profiles[i];
    apps[i].heap_mb = std::max(8, static_cast<int>(profiles[i].heap_mb * opt.scale));
    apps[i].cg = sys::Cgroup(apps_cg.path() / profiles[i].name);
    apps[i].cg.create();
  }

  const int n = static_cast<int>(apps.size());
  std::vector<int> sequence = opt.workload == "zipf" ? zipf_sequence(n, opt.launches, 1.1, opt.seed) : flash_rounds(n);

  std::ofstream out(opt.out);
  std::mt19937_64 rng(opt.seed);
  std::vector<std::uint64_t> last_seq(apps.size(), 0);
  std::vector<unsigned> launches(apps.size(), 0);
  std::map<std::string, std::vector<double>> latency;  // by outcome
  std::map<std::string, int> counts;
  int second_round_hot = 0;
  int foreground = -1;

  for (std::size_t k = 0; k < sequence.size(); ++k) {
    int a = sequence[k];
    App& app = apps[static_cast<std::size_t>(a)];
    auto t0 = Clock::now();
    std::string outcome;

    // The app being opened is foreground from the first moment, as on Android. Without this,
    // the killer sees a half-started app with no importance yet and kills it mid-launch.
    write_meta(opt.meta, app.profile.name, 0, k + 1, launches[static_cast<std::size_t>(a)] + 1);
    set_oom_adj(app.pid, 0);

    if (app.alive()) {
      auto swapped = app.cg.swap_current();
      if (app.command("launch")) {
        outcome = swapped > (static_cast<std::int64_t>(app.heap_mb) << 20) / 20 ? "warm" : "hot";
      } else {
        app.alive();  // reap it; it was killed while we were asking
      }
    }
    if (outcome.empty()) {
      outcome = "cold";
      if (!app.spawn(opt.appsim, opt.seed * 1000 + static_cast<std::uint64_t>(a)) || !app.command("launch")) {
        std::fprintf(stderr, "flashbench: %s failed to start\n", app.profile.name.c_str());
        outcome = "failed";
      }
    }
    double elapsed = ms_since(t0);
    latency[outcome].push_back(elapsed);
    latency["all"].push_back(elapsed);
    ++counts[outcome];
    if (opt.workload == "flash30" && static_cast<int>(k) >= n && outcome == "hot") ++second_round_hot;

    // Importance, as Android would assign it: foreground 0, the app just left 700, cached apps
    // 900+ in order of recency.
    int previous = foreground;
    foreground = a;
    last_seq[static_cast<std::size_t>(a)] = k + 1;
    ++launches[static_cast<std::size_t>(a)];
    std::vector<int> cached;
    for (int i = 0; i < n; ++i)
      if (i != foreground && i != previous && apps[static_cast<std::size_t>(i)].pid > 0) cached.push_back(i);
    std::sort(cached.begin(), cached.end(), [&](int x, int y) { return last_seq[static_cast<std::size_t>(x)] > last_seq[static_cast<std::size_t>(y)]; });
    write_meta(opt.meta, app.profile.name, 0, last_seq[static_cast<std::size_t>(a)], launches[static_cast<std::size_t>(a)]);
    if (previous >= 0 && previous != a) {
      auto& p = apps[static_cast<std::size_t>(previous)];
      write_meta(opt.meta, p.profile.name, 700, last_seq[static_cast<std::size_t>(previous)], launches[static_cast<std::size_t>(previous)]);
      set_oom_adj(p.pid, 700);
      // Like Android's CachedAppOptimizer: compact the app the user just left.
      if (opt.pageout_bg && p.alive()) p.command("pageout");
    }
    for (std::size_t r = 0; r < cached.size(); ++r) {
      auto i = static_cast<std::size_t>(cached[r]);
      int adj = 900 + static_cast<int>(std::min<std::size_t>(r, 99));
      write_meta(opt.meta, apps[i].profile.name, adj, last_seq[i], launches[i]);
      set_oom_adj(apps[i].pid, adj);
    }

    int alive = 0;
    for (auto& x : apps) alive += x.alive();  // reaps any app the kernel or headroomd killed
    char line[300];
    std::snprintf(line, sizeof line, R"({"i":%zu,"app":"%s","outcome":"%s","ms":%.1f,"alive":%d,"usage_mb":%.0f,"swap_mb":%.0f})",
                  k, app.profile.name.c_str(), outcome.c_str(), elapsed, alive, apps_cg.memory_current() / 1048576.0,
                  apps_cg.swap_current() / 1048576.0);
    out << line << '\n';

    // The user spends a moment in the app; meanwhile background apps get push notifications.
    auto dwell_end = Clock::now() + std::chrono::milliseconds(opt.dwell_ms);
    while (Clock::now() < dwell_end) {
      std::vector<std::size_t> bg;
      for (std::size_t i = 0; i < apps.size(); ++i)
        if (static_cast<int>(i) != foreground && apps[i].pid > 0) bg.push_back(i);
      if (!bg.empty() && opt.wake_pct > 0) {
        auto& w = apps[bg[rng() % bg.size()]];
        if (w.alive()) w.command("wake " + std::to_string(opt.wake_pct));
      }
      usleep(100'000);
    }
  }

  auto events = apps_cg.memory_events();
  char summary[600];
  std::snprintf(summary, sizeof summary,
                R"({"workload":"%s","launches":%zu,"hot":%d,"warm":%d,"cold":%d,"failed":%d,"second_round_hot":%d,)"
                R"("p50_ms":%.1f,"p95_ms":%.1f,"warm_p50_ms":%.1f,"cold_p50_ms":%.1f,"kernel_oom_kills":%lld})",
                opt.workload.c_str(), sequence.size(), counts["hot"], counts["warm"], counts["cold"], counts["failed"],
                second_round_hot, percentile(latency["all"], 50), percentile(latency["all"], 95),
                percentile(latency["warm"], 50), percentile(latency["cold"], 50),
                static_cast<long long>(events["oom_kill"] - kernel_kills_before));
  out << summary << '\n';
  std::printf("%s\n", summary);

  for (auto& app : apps) {
    app.send("quit");
    app.stop();
    app.cg.remove();
    std::error_code ec;
    sys::fs::remove(sys::fs::path(opt.meta) / app.profile.name, ec);
  }
  return 0;
}
