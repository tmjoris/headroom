#include "core/catalog.hpp"

namespace headroom {

const std::vector<AppProfile>& catalog() {
  static const std::vector<AppProfile> apps = {
      {"chat", 160, 0.25},          {"social-feed", 300, 0.40},   {"short-video", 380, 0.65},
      {"browser", 320, 0.40},       {"video", 300, 0.60},         {"photo-social", 280, 0.55},
      {"mobile-money", 90, 0.20},   {"music", 160, 0.55},         {"camera", 260, 0.85},
      {"gallery", 200, 0.80},       {"dialer", 60, 0.20},         {"sms", 70, 0.20},
      {"chat-2", 150, 0.30},        {"microblog", 200, 0.40},     {"email", 160, 0.30},
      {"maps", 280, 0.50},          {"ride-hailing", 150, 0.35},  {"ride-hailing-2", 170, 0.35},
      {"shopping", 180, 0.45},      {"stories", 300, 0.65},       {"podcasts", 180, 0.50},
      {"streaming", 260, 0.65},     {"calculator", 30, 0.10},     {"calendar", 60, 0.20},
      {"settings", 50, 0.20},       {"files", 80, 0.30},          {"caller-id", 120, 0.30},
      {"lite-browser", 120, 0.40},  {"wallet", 110, 0.25},        {"assistant", 140, 0.45},
  };
  return apps;
}

}  // namespace headroom
