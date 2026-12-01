#pragma once
#include <string>
#include <vector>

namespace headroom {

// A synthetic app. Sizes and compressibility are rough estimates for the kind of app, not
// measurements of any real product: chat and money apps hold text and small objects that
// compress well; camera, gallery and video apps hold decoded images that barely compress.
struct AppProfile {
  std::string name;
  int heap_mb;
  double random_fraction;  // share of each page filled with random bytes (0 = compresses
                           // extremely well, 1 = does not compress at all)
};

// The 30 apps used for the "30 apps, 2 rounds" benchmark, in launch order.
const std::vector<AppProfile>& catalog();

}  // namespace headroom
