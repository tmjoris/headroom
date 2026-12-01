# Headroom

A small low-memory killer for Linux and Android-style systems, written in C++20, with a benchmark
that replays Tecno's own "30 apps, 2 rounds" test and a more realistic day of phone use. It
deliberately reproduces two bugs from real Android builds and shows how to avoid them.

![Kills before and after the two fixes](docs/killer.png)

## Why

Memory is now the most expensive part of a cheap phone. UBS expects it to reach **34% of a
low-to-mid-range phone's bill of materials by late 2026**, up from 22% in 2024, and Transsion (Tecno,
Infinix, itel) blamed memory prices first when its 2025 profit halved
([TMTPost](https://en.tmtpost.com/post/7866599)). Budget phones such as the Spark Go 3 ship with
4 GB of RAM plus 4 GB of "virtual RAM", and HiOS advertises MemCompress, MemFusion and an
**App Flash Launch test: "30 applications through 2 consecutive rounds of startup"**
([Tecno](https://www.tecno.com/hios/home/)).

Whether app 1 is still in memory when you come back to it is decided by the kernel and a userspace
**low-memory killer** (Android's is `lmkd`). Headroom is a compact version of that killer, built to
learn and measure how those decisions go right and wrong.

## What it does

```
flashbench ──launches──► appsim × 30 (each in its own cgroup, with a heap of chosen compressibility)
     │                          ▲
     └─ writes each app's importance (adj) ──► headroomd ──kills via cgroup.kill──┘
                                                  ▲
                         kernel PSI triggers + memory.stat sampling
```

- **`appsim`** is a synthetic app. Its heap mixes random bytes (images, which barely compress) with
  repetitive data (text and JSON, which compress well) in proportions typical of its kind: chat,
  mobile money, camera, short video and 26 others.
- **`flashbench`** drives a launch sequence, marks importance the way Android does (foreground 0, the
  app just left 700, cached apps 900+ by recency, mirrored into the kernel's `oom_score_adj`), and
  records each relaunch as **hot** (still in RAM), **warm** (alive but partly swapped out) or **cold**
  (killed and restarted).
- **`headroomd`** registers kernel **PSI triggers** on the apps' cgroup, so the kernel wakes it when
  apps stall on memory. It samples refault and reclaim rates, and kills by one of four policies:
  least recently used, biggest first, least often used, or most recently used.

### Running it

![The churn experiment: the naive rule kills apps with 3-4% of memory in use; the guard ignores the churn](docs/churn-run.png)

## What I found

All runs give the apps the same RAM budget (1.6 GB), on Linux 6.18 under WSL2, with results in
[`results/RESULTS.md`](results/RESULTS.md).

### 1. Tecno's benchmark can't be won by choosing smarter victims

Opening 30 apps and then the same 30 again is a cyclic pattern. When they don't all fit, killing the
least recently used app always throws away the very app that is needed next, so **least recently
used scores zero hot relaunches in round 2**. The unit test proves this on paper
(`lru_hits(flash_rounds(30), 29) == 0`), and every policy measured 0 of 30 with swap. The test
therefore rewards fitting more apps (compression, smaller apps), not a cleverer kill order.

### 2. A real low-memory killer bug, reproduced and fixed

On a crDroid build in 2026, Android's compaction pushed apps into zram on an idle phone, normal
background wake-ups pulled the pages straight back, and `lmkd` read the refaults as thrashing,
killing apps **with 7 GB free**
([issue](https://github.com/crdroidandroid/issue_tracker/issues/1187)). I reproduced it with plenty
of free memory, the apps' heaps paged out after use and push-like wake-ups:

| Killer | Apps killed | Memory in use at the worst kill | Cold relaunches |
|---|---|---|---|
| naive "high refaults = thrashing" | **38** | 29% | 32% |
| with the churn guard | **0** | – | 0% |

The guard only believes high refaults when the kernel is actually reclaiming (`pgscan` > 0) or the
cgroup is nearly full, and only if they last about a second. One app being reopened refaults tens of
thousands of pages in a single burst; that is a warm relaunch working as intended.

### 3. Don't kill on every partial stall when swap can absorb it

Swapping to compressed RAM stalls tasks briefly by design. My first killer treated every partial
stall as a reason to kill. Following Android 11+ `lmkd`, it now needs corroboration: swap nearly
used up, or no swap and memory nearly full. On a realistic day:

| Rule | Apps killed | Cold relaunches |
|---|---|---|
| kill on every partial stall | 28 | 16% |
| kill only if swap can't absorb it | **17** | **9%** |

### 4. On a realistic day, frequency beats recency

![Hot, warm and cold relaunches for each kill policy](docs/policy.png)

With compressed RAM, keeping the apps people use most (least often used goes first) gave the most
hot relaunches (71%); biggest-first gave the fewest cold ones (7%). Most-recently-used, the kind of
rule that could look good on a cyclic benchmark, was worst (48% hot, 14% cold).

### 5. A bad setting must never take the killer down

In the same crDroid report, a PSI stall setting longer than the kernel's window made `lmkd` exit on
every restart and froze the whole framework. Headroom clamps out-of-range settings, logs a
warning and keeps running:

```
psi_window_ms=100 is outside [500, 10000]; using 500
psi_full_ms=1500 is outside [1, 500]; using 500
```

### Memory setups, with the caveats that matter

![Relaunch outcomes with the same RAM used three ways](docs/density.png)

This compares the same RAM used three ways. **Read it with care:**

- **RAM only looks best here because my synthetic apps hold no code or resource files.** Real apps
  do, and without swap a phone keeps evicting and re-reading them. That is why real phones use
  zram, and this setup can't show it.
- **"Swap on storage" on WSL is not phone storage.** Windows caches the virtual disk in its own RAM,
  so storage swap here is far faster than a phone's flash would be.

## Bugs I hit on the way

Each is its own commit:

- **The app being opened was killed mid-launch.** The killer saw a half-started app with no
  importance yet and picked it first: 19 of 60 launches failed in the first run.
- **The kernel killed before Headroom did,** and picked by size alone, until flashbench mirrored
  each app's importance into `oom_score_adj`, as Android does.
- **Reopening a swapped-out app looked like thrashing.** Thrashing now has to last about a second.
- **After WSL restarts its VM, the zram module is gone.** The runner loads it first.

## How I checked it works

![The six tests passing](docs/tests.png)

Six tests, one per claim the results rest on: the kernel-file parsers, which app each policy
kills (and never the foreground app), clamping bad settings, telling churn from a real shortage, the
partial-stall rule, and LRU scoring zero on the 30x2 test. CI builds with `-Werror` and runs them on
every push.

## Run it

Needs Linux with cgroup v2, PSI and a zram module, and root for the experiments.

```bash
sudo apt install cmake ninja-build libgtest-dev python3-matplotlib
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
sudo scripts/run_experiments.sh build      # about 30 minutes; restores your swap setup after
python3 scripts/report.py                  # results/RESULTS.md and docs/*.png
```

## Limits

- Synthetic apps hold only anonymous memory, and a "cold start" is just allocating and filling it
  (about 0.3 s), where a real app's cold start takes seconds on a budget phone.
- One run per setting on an x86 PC, not an ARM phone; this kernel's zram offers only lzo, not lz4 or
  zstd.

## What I'd do next

- Add file-backed memory (app code and resources) to `appsim`, so swap versus no swap is fair.
- Run `headroomd` on a rooted Android device or the emulator against real apps.
- Learn the kill order from usage history, as recent research on relaunch prediction does.
