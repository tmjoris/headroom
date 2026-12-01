#include "sys/cgroup.hpp"

#include <fstream>
#include <sstream>

#include "core/kv.hpp"

namespace headroom::sys {

std::optional<std::string> read_file(const fs::path& path) {
  std::ifstream in(path);
  if (!in) return std::nullopt;
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

bool write_file(const fs::path& path, const std::string& value) {
  std::ofstream out(path);
  if (!out) return false;
  out << value;
  out.flush();
  return static_cast<bool>(out);
}

bool Cgroup::create() const {
  std::error_code ec;
  fs::create_directory(dir_, ec);
  return !ec && fs::is_directory(dir_);
}

bool Cgroup::remove() const {
  std::error_code ec;
  return fs::remove(dir_, ec) && !ec;
}

bool Cgroup::enable_memory_controller() const { return set("cgroup.subtree_control", "+memory"); }

bool Cgroup::set(const std::string& file, const std::string& value) const { return write_file(dir_ / file, value); }

bool Cgroup::add_process(int pid) const { return set("cgroup.procs", std::to_string(pid)); }

bool Cgroup::kill_all() const { return set("cgroup.kill", "1"); }

bool Cgroup::populated() const {
  auto events = parse_key_values(read_file(dir_ / "cgroup.events").value_or(""));
  auto it = events.find("populated");
  return it != events.end() && it->second == 1;
}

std::int64_t Cgroup::memory_current() const {
  return parse_limit(read_file(dir_ / "memory.current").value_or("0")).value_or(0);
}

std::int64_t Cgroup::swap_current() const {
  return parse_limit(read_file(dir_ / "memory.swap.current").value_or("0")).value_or(0);
}

std::optional<std::int64_t> Cgroup::memory_max() const {
  return parse_limit(read_file(dir_ / "memory.max").value_or("max"));
}

std::map<std::string, std::int64_t> Cgroup::memory_stat() const {
  return parse_key_values(read_file(dir_ / "memory.stat").value_or(""));
}

std::map<std::string, std::int64_t> Cgroup::memory_events() const {
  return parse_key_values(read_file(dir_ / "memory.events").value_or(""));
}

std::vector<Cgroup> Cgroup::children() const {
  std::vector<Cgroup> out;
  std::error_code ec;
  for (auto& entry : fs::directory_iterator(dir_, ec))
    if (entry.is_directory()) out.emplace_back(entry.path());
  return out;
}

}  // namespace headroom::sys
