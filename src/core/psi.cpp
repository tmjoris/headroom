#include "core/psi.hpp"

#include <charconv>
#include <string>

namespace headroom {

namespace {

// Reads the value of "name=<number>" from a PSI line.
template <typename T>
bool field(std::string_view line, std::string_view name, T& out) {
  auto key = std::string(name) + "=";
  auto at = line.find(key);
  if (at == std::string_view::npos) return false;
  auto start = line.data() + at + key.size();
  auto end = line.data() + line.size();
  auto [ptr, ec] = std::from_chars(start, end, out);
  return ec == std::errc{} && ptr != start;
}

std::optional<PsiLine> parse_line(std::string_view line) {
  PsiLine p;
  if (field(line, "avg10", p.avg10) && field(line, "avg60", p.avg60) &&
      field(line, "avg300", p.avg300) && field(line, "total", p.total_us))
    return p;
  return std::nullopt;
}

}  // namespace

std::optional<PsiStats> parse_psi(std::string_view text) {
  std::optional<PsiLine> some, full;
  while (!text.empty()) {
    auto nl = text.find('\n');
    auto line = text.substr(0, nl);
    text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    if (line.starts_with("some ")) some = parse_line(line);
    else if (line.starts_with("full ")) full = parse_line(line);
  }
  if (!some) return std::nullopt;
  return PsiStats{*some, full};
}

}  // namespace headroom
