#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace headroom {

// Parses "key value" lines, as found in /proc/vmstat and cgroup memory.stat.
// Lines that don't fit the pattern are skipped rather than failing the whole read.
std::map<std::string, std::int64_t> parse_key_values(std::string_view text);

// Parses a single integer file such as memory.current. "max" (no limit) returns nullopt.
std::optional<std::int64_t> parse_limit(std::string_view text);

}  // namespace headroom
