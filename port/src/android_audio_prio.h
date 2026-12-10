// wwe2k15 Android: audio threads at Android's audio priority (from the WWE 2K14 port's audio_health.h, BSD-3-Clause).
// Crackling audio on busy phones: the game's audio chain (Wwise's mixer "AK::EventManage", its stream reader "AK::IOThread" and the SDK's
// "Audio Worker") ran at the normal priority next to the busy game threads. Every 5 s, for 2 minutes, each of those threads not seen yet gets
// Android's audio priority (nice -16, else -8, else -4, the first the phone accepts). Never pinned to a core. One log line per thread.
#pragma once

#if defined(__ANDROID__)

#include <rex/logging.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <set>
#include <sys/resource.h>
#include <thread>
#include <unistd.h>

namespace wwe2k15::audioprio {

inline constexpr const char* kThreads[] = {"AK::EventManage", "AK::IOThread", "Audio Worker"};
inline constexpr int kCount = 3;
inline constexpr int kNiceTries[] = {-16, -8, -4};

inline int Index(const char* comm) {
  for (int i = 0; i < kCount; ++i)
    if (std::strncmp(comm, kThreads[i], std::strlen(kThreads[i])) == 0) return i;
  return -1;
}

inline void Loop() {
  std::set<int> done;
  bool found[kCount] = {};
  const auto t0 = std::chrono::steady_clock::now();
  for (;;) {
    if (DIR* d = opendir("/proc/self/task")) {
      while (dirent* e = readdir(d)) {
        const int tid = std::atoi(e->d_name);
        if (tid <= 0 || done.count(tid)) continue;
        char path[64], comm[32] = {};
        std::snprintf(path, sizeof path, "/proc/self/task/%d/comm", tid);
        FILE* f = std::fopen(path, "r");
        if (!f) continue;
        const size_t n = std::fread(comm, 1, sizeof comm - 1, f);
        std::fclose(f);
        comm[n] = 0;
        if (char* nl = std::strchr(comm, '\n')) *nl = 0;
        const int which = Index(comm);
        if (which < 0) continue;
        done.insert(tid);
        found[which] = true;
        const int before = getpriority(PRIO_PROCESS, tid);
        int took = 0, err = 0;
        for (int nice : kNiceTries) {
          if (setpriority(PRIO_PROCESS, tid, nice) == 0) {
            took = nice;
            break;
          }
          err = errno;
        }
        if (took)
          REXLOG_INFO("[wwe2k15][audio] priority: thread '{}' ({}) nice {} -> {}", comm, tid, before, took);
        else
          REXLOG_INFO("[wwe2k15][audio] priority: thread '{}' ({}) stays at nice {}: every raise refused ({})", comm, tid, before,
                      std::strerror(err));
      }
      closedir(d);
    }
    bool all = true;
    for (bool f : found) all = all && f;
    if (all || std::chrono::steady_clock::now() - t0 > std::chrono::seconds(120)) return;
    std::this_thread::sleep_for(std::chrono::seconds(5));
  }
}

inline void Start() {
  static std::atomic<bool> started{false};
  if (started.exchange(true)) return;
  std::thread(Loop).detach();
}

}  // namespace wwe2k15::audioprio

#else
namespace wwe2k15::audioprio {
inline void Start() {}
}  // namespace wwe2k15::audioprio
#endif
