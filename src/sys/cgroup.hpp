#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace headroom::sys {

namespace fs = std::filesystem;

// Whole-file read and write, the way cgroup and /proc files are meant to be used.
std::optional<std::string> read_file(const fs::path& path);
bool write_file(const fs::path& path, const std::string& value);

// A cgroup v2 directory, e.g. /sys/fs/cgroup/headroom/apps/chat.
class Cgroup {
 public:
  explicit Cgroup(fs::path dir) : dir_(std::move(dir)) {}

  const fs::path& path() const { return dir_; }
  std::string name() const { return dir_.filename().string(); }

  bool create() const;                       // mkdir; fine if it already exists
  bool remove() const;                       // rmdir; only works once empty
  bool enable_memory_controller() const;     // lets children have memory.* files
  bool set(const std::string& file, const std::string& value) const;
  bool add_process(int pid) const;
  bool kill_all() const;                     // cgroup.kill: SIGKILL everything inside, at once

  bool populated() const;                    // any live process inside?
  std::int64_t memory_current() const;       // bytes, 0 if unreadable
  std::int64_t swap_current() const;
  std::optional<std::int64_t> memory_max() const;  // nullopt = no limit
  std::map<std::string, std::int64_t> memory_stat() const;
  std::map<std::string, std::int64_t> memory_events() const;
  std::vector<Cgroup> children() const;

 private:
  fs::path dir_;
};

}  // namespace headroom::sys
