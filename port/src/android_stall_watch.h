// wwe2k15 Android: stall watcher. The game freezes for about 0.4 s every ~10 s in matches and the log shows only the
// result ("max gap 400 ms"), not the cause. This thread polls the guest frame counter; when no frame has been presented
// for kThresholdMs it samples every thread of the process twice, 60 ms apart, from /proc/self/task/<tid>
// (state, CPU ticks, core, the syscall it is blocked in), and logs the busiest / non-waiting ones under "[stall]".
// arm64 syscall numbers worth knowing: 98 futex, 29 ioctl, 63 read, 64 write, 56 openat, 82 fsync, 73 ppoll,
// 22 epoll_pwait, 101/115 nanosleep, 222 mmap, 226 mprotect, 233 madvise.
#pragma once

#if defined(__ANDROID__)

#include <rex/logging.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <map>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

extern std::atomic<uint64_t> g_wwe2k15_present_count;  // framerate_hook.cpp

namespace wwe2k15::stallwatch {

constexpr int kThresholdMs = 200;
constexpr int kMaxReports = 60;

struct T {
  std::string name;
  char state = '?';
  uint64_t ticks = 0;
  int core = -1;
  std::string sys;
};

inline std::string Slurp(const char* path, size_t cap = 256) {
  FILE* f = std::fopen(path, "r");
  if (!f) return {};
  char buf[512];
  size_t n = std::fread(buf, 1, std::min(cap, sizeof buf - 1), f);
  std::fclose(f);
  buf[n] = 0;
  while (n && (buf[n - 1] == '\n' || buf[n - 1] == ' ')) buf[--n] = 0;
  return buf;
}

inline std::map<int, T> Snapshot() {
  std::map<int, T> out;
  DIR* d = opendir("/proc/self/task");
  if (!d) return out;
  while (dirent* e = readdir(d)) {
    const int tid = std::atoi(e->d_name);
    if (tid <= 0) continue;
    char p[64];
    std::snprintf(p, sizeof p, "/proc/self/task/%d/stat", tid);
    const std::string s = Slurp(p, 511);
    const size_t lp = s.find('('), rp = s.rfind(')');
    if (lp == std::string::npos || rp == std::string::npos || rp + 2 >= s.size()) continue;
    T t;
    t.name = s.substr(lp + 1, rp - lp - 1);
    t.state = s[rp + 2];
    unsigned long ut = 0, st = 0;
    int core = -1;
    // after "<state> ": ppid pgrp session tty tpgid flags minflt cminflt majflt cmajflt utime stime ... (field 39 = core)
    if (std::sscanf(s.c_str() + rp + 4, "%*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &ut, &st) == 2) t.ticks = ut + st;
    {  // processor: field 39 = the 37th token after the state
      const char* q = s.c_str() + rp + 4;
      for (int i = 0; i < 35 && q; ++i) { q = std::strchr(q, ' '); if (q) ++q; }
      if (q) core = std::atoi(q);
      t.core = core;
    }
    std::snprintf(p, sizeof p, "/proc/self/task/%d/syscall", tid);
    t.sys = Slurp(p, 40);
    if (t.sys.empty()) t.sys = "?";
    const size_t sp = t.sys.find(' ');
    if (sp != std::string::npos) t.sys.resize(sp);
    out[tid] = std::move(t);
  }
  closedir(d);
  return out;
}

inline void Loop() {
  using clk = std::chrono::steady_clock;
  uint64_t last = g_wwe2k15_present_count.load(std::memory_order_relaxed);
  auto last_change = clk::now();
  bool reported = false;
  int reports = 0;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    const uint64_t now = g_wwe2k15_present_count.load(std::memory_order_relaxed);
    const auto t = clk::now();
    if (now != last) {
      if (reported) {
        REXLOG_INFO("[stall] ended: no frame for {} ms",
                    std::chrono::duration_cast<std::chrono::milliseconds>(t - last_change).count());
        reported = false;
      }
      last = now;
      last_change = t;
      continue;
    }
    if (reported || reports >= kMaxReports || now < 600) continue;  // not while loading
    const auto idle = std::chrono::duration_cast<std::chrono::milliseconds>(t - last_change).count();
    if (idle < kThresholdMs) continue;
    reported = true;
    ++reports;
    auto a = Snapshot();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    auto b = Snapshot();
    struct Row { int tid; T t; uint64_t d; };
    std::vector<Row> rows;
    int waiting = 0;
    for (auto& [tid, tb] : b) {
      uint64_t d = 0;
      if (auto it = a.find(tid); it != a.end()) d = tb.ticks - it->second.ticks;
      const bool futex = tb.sys == "98";
      if (d == 0 && tb.state != 'R' && (futex || tb.sys == "?" || tb.sys == "73" || tb.sys == "22")) { ++waiting; continue; }
      rows.push_back({tid, tb, d});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) { return x.d != y.d ? x.d > y.d : x.tid < y.tid; });
    std::string line;
    int shown = 0;
    for (const Row& r : rows) {
      if (shown++ >= 14) break;
      char buf[160];
      std::snprintf(buf, sizeof buf, " | %s t%d c%d %c cpu+%llu sys=%s", r.t.name.c_str(), r.tid, r.t.core, r.t.state,
                    static_cast<unsigned long long>(r.d), r.t.sys.c_str());
      line += buf;
    }
    REXLOG_INFO("[stall] #{} no frame for {} ms (frame {}); {} threads waiting; active:{}", reports, idle, now, waiting,
                line);
  }
}

inline void Start() {
  static std::atomic<bool> started{false};
  if (!started.exchange(true)) std::thread(Loop).detach();
}

}  // namespace wwe2k15::stallwatch

#endif
