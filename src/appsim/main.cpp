// appsim: one synthetic app.
//
//   appsim <heap_mb> <random_fraction> <seed>
//
// On start it allocates its heap, fills it (part random bytes, part repetitive "UI" data, so it
// compresses roughly like the kind of app it stands for) and prints "ready <ms>". Then it reads
// commands, one per line, on stdin:
//
//   launch      touch every page, as if the app were redrawn; prints "ok <ms>"
//   wake <pct>  touch pct% of pages, like handling a push notification; prints "ok <ms>"
//   pageout     madvise(MADV_PAGEOUT) the heap, like Android's cached-app compaction; prints "ok 0"
//   quit
//
// Touching a page that was swapped out forces the kernel to bring it back (a refault), so the
// time "launch" takes is the cost of returning to this app.
#include <sys/mman.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

namespace {

constexpr std::size_t kPage = 4096;

double ms_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

struct XorShift {
  std::uint64_t s;
  std::uint64_t next() {
    s ^= s << 13;
    s ^= s >> 7;
    s ^= s << 17;
    return s;
  }
};

// Repetitive text, standing in for UI strings, JSON and other data that compresses well.
constexpr char kPattern[] = "{\"id\":1042,\"type\":\"message\",\"text\":\"Habari, uko wapi?\",\"read\":false} ";

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: appsim <heap_mb> <random_fraction> <seed>\n");
    return 2;
  }
  const std::size_t bytes = static_cast<std::size_t>(std::atol(argv[1])) * 1024 * 1024;
  const double random_fraction = std::atof(argv[2]);
  XorShift rng{static_cast<std::uint64_t>(std::atoll(argv[3])) * 2654435761ULL + 1};

  auto t0 = std::chrono::steady_clock::now();
  void* mem = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (mem == MAP_FAILED) {
    std::perror("mmap");
    return 1;
  }
  auto* heap = static_cast<unsigned char*>(mem);
  const std::size_t pages = bytes / kPage;
  const std::size_t random_bytes = static_cast<std::size_t>(random_fraction * kPage) & ~std::size_t{7};

  for (std::size_t p = 0; p < pages; ++p) {
    unsigned char* page = heap + p * kPage;
    for (std::size_t i = 0; i < random_bytes; i += 8) {
      std::uint64_t r = rng.next();
      std::memcpy(page + i, &r, 8);
    }
    for (std::size_t i = random_bytes; i < kPage; ++i) page[i] = static_cast<unsigned char>(kPattern[i % (sizeof(kPattern) - 1)]);
  }
  std::printf("ready %.1f\n", ms_since(t0));
  std::fflush(stdout);

  volatile std::uint64_t sink = 0;  // stops the compiler optimising the page touches away
  std::string line;
  while (std::getline(std::cin, line)) {
    auto start = std::chrono::steady_clock::now();
    if (line == "launch") {
      for (std::size_t p = 0; p < pages; ++p) {
        sink = sink + heap[p * kPage];
        heap[p * kPage + kPage - 1] ^= 1;  // a write, as a redraw would do
      }
    } else if (line.rfind("wake ", 0) == 0) {
      double pct = std::atof(line.c_str() + 5);
      std::size_t n = static_cast<std::size_t>(pages * pct / 100.0);
      for (std::size_t i = 0; i < n; ++i) sink = sink + heap[(rng.next() % pages) * kPage];
    } else if (line == "pageout") {
      madvise(heap, bytes, MADV_PAGEOUT);
    } else if (line == "quit") {
      break;
    } else {
      std::printf("error unknown command\n");
      std::fflush(stdout);
      continue;
    }
    std::printf("ok %.1f\n", ms_since(start));
    std::fflush(stdout);
  }
  munmap(heap, bytes);
  return 0;
}
