#include "core/kv.hpp"

#include <charconv>

namespace headroom {

namespace {
std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    s.remove_suffix(1);
  return s;
}
}  // namespace

std::map<std::string, std::int64_t> parse_key_values(std::string_view text) {
  std::map<std::string, std::int64_t> out;
  while (!text.empty()) {
    auto nl = text.find('\n');
    auto line = trim(text.substr(0, nl));
    text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);

    auto sp = line.find(' ');
    if (sp == std::string_view::npos) continue;
    auto key = line.substr(0, sp);
    auto val = trim(line.substr(sp + 1));
    std::int64_t v{};
    auto [ptr, ec] = std::from_chars(val.data(), val.data() + val.size(), v);
    if (ec == std::errc{} && ptr == val.data() + val.size()) out.emplace(std::string(key), v);
  }
  return out;
}

std::optional<std::int64_t> parse_limit(std::string_view text) {
  text = trim(text);
  if (text == "max") return std::nullopt;
  std::int64_t v{};
  auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), v);
  if (ec != std::errc{} || ptr != text.data() + text.size()) return std::nullopt;
  return v;
}

}  // namespace headroom
