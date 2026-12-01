#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

namespace headroom {

// One line of a pressure file, e.g.
//   some avg10=1.25 avg60=0.40 avg300=0.10 total=123456
// "some" = at least one task was stalled waiting for memory.
// "full" = every non-idle task was stalled at once.
struct PsiLine {
  double avg10 = 0, avg60 = 0, avg300 = 0;
  std::uint64_t total_us = 0;
};

struct PsiStats {
  PsiLine some;
  std::optional<PsiLine> full;  // cpu.pressure on older kernels has no "full" line
};

std::optional<PsiStats> parse_psi(std::string_view text);

}  // namespace headroom
