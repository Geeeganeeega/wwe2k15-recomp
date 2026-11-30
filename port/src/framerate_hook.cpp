// wwe2k15 - frame-rate control
//
// sub_82AB14C8(fps) is the title's SetFrameRate (TU4 address): it accepts 25/30/50/60 and
// fills the timing struct at 0x838DC7A8 (+8 = fps, +40 = ms per frame, float steps at
// +28/+32/+60/+64), the same design as WWE '12's sub_82827918. Game logic and the present
// interval both follow it, so forcing 60 here (cvar wwe2k15_60fps) keeps animation speed
// correct, unlike only presenting more often.

#include "generated/default/wwe2k15_init.h"

#include <algorithm>
#include <cstdio>
#include <cmath>
#include <chrono>
#include <thread>
#include <atomic>
#include <cstring>
#include <string>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <rex/cvar.h>
#include "platform_time.h"
#include <rex/logging/macros.h>

REXCVAR_DEFINE_BOOL(wwe2k15_show_fps, false, "WWE2K15", "Show an FPS counter in the game");
REXCVAR_DEFINE_BOOL(wwe2k15_mods, true, "WWE2K15", "Load replacement files from the mods folder");
REXCVAR_DEFINE_STRING(wwe2k15_mods_dir, "", "WWE2K15",
                      "The mods folder (empty: mods beside the exe; Android: the launcher passes Download/2K15/mods)");

REXCVAR_DEFINE_BOOL(wwe2k15_60fps, true, "WWE2K15",
                    "Entrances and victory scenes at 60 FPS (50 on PAL) instead of the console's 30 (25); false = original 30");

REX_EXTERN(__imp__sub_82AB14C8);
REX_EXTERN(__imp__sub_82BADF20);

// ---- Real-time 30 FPS step (no slow motion on devices that cannot hold 60).
// Ported from the WWE 2K14 port (Jarrodfeng/wwe2k14-recomp, src/step_rate.h, BSD 3-Clause): the game advances by a
// fixed step per update (1/60 s at its word 60), so a device that only manages 40 fps plays the match at 2/3 speed.
// Step 30 rewrites the timing struct's time fields for 30 updates a second (each update covers 1/30 s, so the game
// runs at real speed at 30 fps) while the frame-rate word stays at the game's 60: the game reads a word of 30 as
// "entrance / cinematic" and would take those code paths in the match (2K14 Session 83, GitHub #63). The guest
// vblank runs at 30 Hz to match (the word's present interval is 1). 2K15's timing struct has 2K14's layout
// (0x838DC7A8 here, 0x8392DC38 in 2K14): +8 word, +0x1C s per update, +0x20 rate, +0x24 ms per update (float),
// +0x28 ms per update (int), +0x3C 60/rate, +0x40 rate/60; its three writers are the hooks in this file.
//   wwe2k15_step30 = 0 off (the game's own rates), 1 always, 2 automatic (60 until a match cannot hold it).
// Not ported (2K14 Session 83): its fix for timed cues that wait for an exact update count (a Royal Rumble entrant's
// bell); at step 30 such a cue could be skipped. Watch for it in testing.
REXCVAR_DEFINE_INT32(wwe2k15_step30, 0, "WWE2K15",
                     "Real-time 30 FPS step: 0 off, 1 always, 2 automatic (when the game cannot hold 60 it runs at "
                     "real speed at 30 fps instead of in slow motion)")
    .range(0, 2);
REXCVAR_DEFINE_INT32(wwe2k15_step30_auto_ms, 20, "WWE2K15",
                     "wwe2k15_step30=2: average frame time (ms) over two 90-frame windows that switches to the 30 step")
    .range(17, 40);

namespace wwe2k15::step30 {
constexpr uint32_t kBlock = 0x838DC7A8;
constexpr uint32_t kWord = kBlock + 8;
std::atomic<uint32_t> g_game_word{0};  // the game's own word (60 / 30 / 50 / 25), 0 = not seen yet
std::atomic<bool> g_on{false};         // the 30 step is applied
std::atomic<uint32_t> g_effective{0};  // the update rate when the word is kept at the game's (30 / 25), else 0

inline uint32_t Load(uint8_t* base, uint32_t a) {
  const uint8_t* p = base + a;
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
inline void Store(uint8_t* base, uint32_t a, uint32_t v) {
  uint8_t* p = base + a;
  p[0] = uint8_t(v >> 24), p[1] = uint8_t(v >> 16), p[2] = uint8_t(v >> 8), p[3] = uint8_t(v);
}
inline void StoreF(uint8_t* base, uint32_t a, float f) {
  uint32_t v;
  std::memcpy(&v, &f, 4);
  Store(base, a, v);
}
// Writes the fields for game word g at half its update rate (on) or the game's own (off). A stock 30 (25) fps scene
// would become 15: not a rate the game knows, so it keeps its own 30.
inline void WriteFields(uint8_t* base, uint32_t g, bool on) {
  if (g != 25 && g != 30 && g != 50 && g != 60) return;
  uint32_t s = on ? g / 2 : g;
  if (s < 25) s = g;
  const bool keep_word = s != g;
  g_effective.store(keep_word ? s : 0, std::memory_order_relaxed);
  const float rate = float(s);
  Store(base, kWord, g);
  StoreF(base, kBlock + 0x1C, 1.0f / rate);
  StoreF(base, kBlock + 0x20, rate);
  StoreF(base, kBlock + 0x24, 1000.0f / rate);
  Store(base, kBlock + 0x28, 1000u / s);
  StoreF(base, kBlock + 0x3C, 60.0f / rate);
  StoreF(base, kBlock + 0x40, rate / 60.0f);
  static uint32_t vblank_set = 0;
  const uint32_t vb = keep_word ? s : 0;
  if (vb != vblank_set) {
    rex::cvar::SetFlagByName("gpu_vblank_rate_override_hz", std::to_string(vb));
    vblank_set = vb;
  }
}
// Around each of the game's three timing writers: the original sees the game's own word, then the fields are
// rewritten for the step.
template <typename F>
inline void Wrap(F original, PPCContext& ctx, uint8_t* base) {
  if (!g_on.load(std::memory_order_relaxed)) {
    original(ctx, base);
    if (const uint32_t w = Load(base, kWord); w == 25 || w == 30 || w == 50 || w == 60)
      g_game_word.store(w, std::memory_order_relaxed);
    return;
  }
  const uint32_t g = g_game_word.load(std::memory_order_relaxed);
  if (g) Store(base, kWord, g);
  original(ctx, base);
  const uint32_t g2 = Load(base, kWord);
  if (g2 != g) REXLOG_INFO("[wwe2k15][step30] game word {} -> {}", g, g2);
  g_game_word.store(g2, std::memory_order_relaxed);
  WriteFields(base, g2, true);
}
inline void TurnOn(uint8_t* base, const char* why) {
  if (g_on.exchange(true, std::memory_order_relaxed)) return;
  uint32_t g = g_game_word.load(std::memory_order_relaxed);
  if (!g) g = Load(base, kWord), g_game_word.store(g, std::memory_order_relaxed);
  WriteFields(base, g, true);
  REXLOG_INFO("[wwe2k15][step30] on ({}): game word {}, updates per second now {}", why, g,
              g_effective.load(std::memory_order_relaxed) ? g_effective.load(std::memory_order_relaxed) : g);
}
inline void TurnOff(uint8_t* base) {
  if (!g_on.exchange(false, std::memory_order_relaxed)) return;
  const uint32_t g = g_game_word.load(std::memory_order_relaxed);
  WriteFields(base, g, false);
  REXLOG_INFO("[wwe2k15][step30] off: trying the game's {} again", g);
}
// Once per presented frame: "always" turns on as soon as the timing struct is set up. "Automatic" turns on after
// three 90-frame windows slower than wwe2k15_step30_auto_ms at the game's 60 (slow motion); loading pauses (a frame
// gap over 100 ms) are left out, so menus and loading screens do not switch it on. While on, it tries 60 again
// after 20 s, then 40, 80, 160, 300 s (each time the phone still cannot hold 60, it waits twice as long); a phone
// that holds 60 again stays there.
inline void OnPresent(uint8_t* base, uint64_t now_us) {
  const int32_t mode = REXCVAR_GET(wwe2k15_step30);
  if (!base || mode == 0) return;
  static uint64_t on_since = 0, retry_us = 20000000;
  static bool auto_on = false;
  if (g_on.load(std::memory_order_relaxed)) {
    if (mode == 2 && auto_on && now_us - on_since > retry_us) {
      TurnOff(base);
      auto_on = false;
      retry_us = std::min<uint64_t>(retry_us * 2, 300000000);
    }
    return;
  }
  const uint32_t w = Load(base, kWord);
  if (w != 60 && w != 50) return;  // not set up yet, or a 30 fps scene (it keeps its own rate)
  if (!g_game_word.load(std::memory_order_relaxed)) g_game_word.store(w, std::memory_order_relaxed);
  if (mode == 1) {
    TurnOn(base, "always");
    return;
  }
  static uint64_t last = 0, sum = 0, off_since = 0;
  static uint32_t frames = 0, slow = 0;
  if (!off_since) off_since = now_us;
  if (last) {
    const uint64_t d = now_us - last;
    if (d < 100000) sum += d, ++frames;  // a longer gap is a loading pause, not the game's pace
  }
  last = now_us;
  if (frames < 90) return;
  const double avg_ms = sum / 1000.0 / frames;
  sum = 0, frames = 0;
  slow = avg_ms > REXCVAR_GET(wwe2k15_step30_auto_ms) ? slow + 1 : 0;
  if (slow == 0 && now_us - off_since > 30000000) retry_us = 20000000;  // held 60 for 30 s: back to quick retries
  if (slow >= 3) {
    REXLOG_INFO("[wwe2k15][step30] the game cannot hold its 60 ({:.1f} ms per frame): it would run in slow motion",
                avg_ms);
    slow = 0;
    TurnOn(base, "automatic");
    auto_on = true;
    on_since = now_us;
    off_since = 0;
  }
}
}  // namespace wwe2k15::step30

// The update rate when the 30 step keeps the word at 60 (android_frame.h paces frames to it), else 0.
uint32_t Wwe2k15StepEffectiveRate() { return wwe2k15::step30::g_effective.load(std::memory_order_relaxed); }

extern std::atomic<uint64_t> g_wwe2k15_gpu_wait_us;

// Guest presents per second (x10) and the worst frame time (us) over the last second, for the
// in-game FPS counter (wwe2k15_app.h).
std::atomic<uint32_t> g_wwe2k15_fps_x10{0};
std::atomic<uint32_t> g_wwe2k15_worst_frame_us{0};
std::atomic<uint64_t> g_wwe2k15_present_count{0};  // heartbeat for the freeze watchdog

namespace {
std::atomic<uint32_t> g_calls{0};
}

extern "C" REX_FUNC(sub_82AB14C8) {
  const uint32_t requested = ctx.r3.u32;
  uint32_t applied = requested;
  if (REXCVAR_GET(wwe2k15_60fps)) {
    if (requested == 30) applied = 60;
    else if (requested == 25) applied = 50;
  }
  const uint32_t n = g_calls.fetch_add(1);
  if (n < 32 || n % 100 == 0) {
    REXLOG_INFO("SetFrameRate({}) -> {} (call {}, lr {:08X})", requested, applied, n,
                uint32_t(ctx.lr));
  }
  ctx.r3.u64 = applied;
  wwe2k15::step30::Wrap(__imp__sub_82AB14C8, ctx, base);
}


// "Drop to 30 (25) fps" (sub_82AB1668, TU4) and "back to 60 (50)" (sub_82AB1708): the game drops to 30
// for entrances and victory scenes by rewriting its timing struct (0x838DC7A8: +8 fps, +28/+32/+36/+60/+64
// per-frame steps, +40 ms per frame; same design as WWE '12's sub_82827AB8/B58). With wwe2k15_60fps the drop
// is skipped, so game logic and presents both stay at 60 and the scene plays at the right speed.
REX_EXTERN(__imp__sub_82AB1668);
REX_EXTERN(__imp__sub_82AB1708);

REXCVAR_DEFINE_INT32(wwe2k15_60fps_auto_ms, 26, "WWE2K15",
                     "Average frame time (ms) above which a scene at 60 fps is given up (wwe2k15_60fps_auto)")
    .range(10, 60);

REXCVAR_DEFINE_BOOL(wwe2k15_60fps_auto, true, "WWE2K15",
                    "If an entrance/victory scene cannot hold 60 fps (slow GPU or CPU: the scene would run in slow motion), "
                    "go back to the game's 30 fps for it and the rest of the session");

namespace {
std::atomic<bool> g_scene_at60{false};
std::atomic<uint64_t> g_scene_start_us{0};
std::atomic<bool> g_auto_off{false};  // a PC that cannot hold 60 in scenes: they stay at the game's 30
PPCContext g_drop_ctx;                 // registers at the last "drop to 30" call (to run it later)
uint8_t* g_drop_base = nullptr;
uint64_t NowUsEarly() { return wwe2k15::NowUs(); }
}  // namespace

// True while an entrance/victory scene that the game wants at 30 runs at 60 instead.
bool Wwe2k15SceneAt60() { return g_scene_at60.load(std::memory_order_relaxed); }

extern "C" REX_FUNC(sub_82AB1668) {
  const uint64_t mode = REX_LOAD_U32(0x838DC7B0);
  if (REXCVAR_GET(wwe2k15_60fps) && !g_auto_off.load(std::memory_order_relaxed) &&
      !wwe2k15::step30::g_on.load(std::memory_order_relaxed)) {
    g_drop_ctx = ctx;
    g_drop_base = base;
    g_scene_at60.store(true, std::memory_order_relaxed);
    g_scene_start_us.store(NowUsEarly(), std::memory_order_relaxed);
    REXLOG_INFO("[fps] game drops to 30 (mode {}): kept at 60", mode);
    return;
  }
  g_scene_start_us.store(NowUsEarly(), std::memory_order_relaxed);
  REXLOG_INFO("[fps] game drops to 30 (mode {})", mode);
  wwe2k15::step30::Wrap(__imp__sub_82AB1668, ctx, base);
}

extern "C" REX_FUNC(sub_82AB1708) {
  const uint64_t start = g_scene_start_us.exchange(0, std::memory_order_relaxed);
  if (start) REXLOG_INFO("[fps] back to 60 after {:.2f} s", (NowUsEarly() - start) / 1e6);
  g_scene_at60.store(false, std::memory_order_relaxed);
  wwe2k15::step30::Wrap(__imp__sub_82AB1708, ctx, base);
}
// D3D present (sub_82BADF20, base sub_82BA5FA8). Every 5 s, log the guest frame pacing:
// frames, mean/max time between presents, share of it spent waiting for the GPU ring, and
// the fps the title's timing struct asks for.
namespace {
uint64_t NowUs() { return wwe2k15::NowUs(); }
// Called once per present. While a scene runs at 60 instead of the game's 30, if the average frame time stays
// above 26 ms for two windows of 90 frames the PC cannot hold it (the game's logic follows the frame rate, so
// the scene would play in slow motion): run the game's own "drop to 30" now and keep it for the session.
void SceneWatch(uint64_t now) {
  static uint64_t last = 0, sum = 0;
  static uint32_t frames = 0, slow = 0;
  if (!g_scene_at60.load(std::memory_order_relaxed)) {
    last = 0, sum = 0, frames = 0, slow = 0;
    return;
  }
  if (last) {
    sum += now - last;
    ++frames;
  }
  last = now;
  if (frames < 90) return;
  const double avg_ms = sum / 1000.0 / frames;
  sum = 0, frames = 0;
  slow = avg_ms > REXCVAR_GET(wwe2k15_60fps_auto_ms) ? slow + 1 : 0;
  if (slow < 2 || !REXCVAR_GET(wwe2k15_60fps_auto) || !g_drop_base) return;
  g_scene_at60.store(false, std::memory_order_relaxed);
  g_auto_off.store(true, std::memory_order_relaxed);
  PPCContext c = g_drop_ctx;
  __imp__sub_82AB1668(c, g_drop_base);
  REXLOG_INFO("[fps] scene cannot hold 60 fps ({:.1f} ms per frame): the game's 30 fps is used for scenes from now on",
              avg_ms);
}
struct PaceStats {
  uint64_t window_start = 0, last = 0, max_gap = 0, wait_at_start = 0;
  uint32_t frames = 0;
} g_pace;
struct Counter {
  uint64_t start = 0, worst = 0;
  uint32_t frames = 0;
} g_counter;
}  // namespace

// Called once per guest present: by the Swap hook below, or in wwe2k15_native.exe (where re:Blue
// overrides D3DDevice_Swap itself) from the renderer's per-frame tick (Wwe12DisplayOnFrame). `base`
// is null there: the title fps read from guest memory is then left out of the log line.
void Wwe2k15RingLockOnPresent();  // render_wait_hook.cpp (issue #33)
#if defined(__ANDROID__)
void Wwe2k15AndroidOnPresent();  // android_frame.h: frame pacing, performance hint (phone only)
#endif

void Wwe2k15OnGuestPresent(uint8_t* base) {
  Wwe2k15RingLockOnPresent();
  g_wwe2k15_present_count.fetch_add(1, std::memory_order_relaxed);
  const uint64_t now = NowUs();
  SceneWatch(now);
  if (!g_scene_at60.load(std::memory_order_relaxed)) wwe2k15::step30::OnPresent(base, now);
  Counter& c = g_counter;
  if (!c.start) {
    c.start = now;
  } else {
    ++c.frames;
    if (g_pace.last) c.worst = std::max(c.worst, now - g_pace.last);
    if (now - c.start >= 1000000) {
      g_wwe2k15_fps_x10.store(uint32_t(c.frames * 1e7 / double(now - c.start)));
      g_wwe2k15_worst_frame_us.store(uint32_t(c.worst));
      c = Counter{};
      c.start = now;
    }
  }
  PaceStats& p = g_pace;
  if (!p.window_start) {
    p.window_start = p.last = now;
    p.wait_at_start = g_wwe2k15_gpu_wait_us.load();
  } else {
    p.max_gap = std::max(p.max_gap, now - p.last);
    p.last = now;
    ++p.frames;
    const uint64_t span = now - p.window_start;
    if (span >= 5000000) {
      const uint64_t wait = g_wwe2k15_gpu_wait_us.load() - p.wait_at_start;
      REXLOG_INFO("Guest pacing: {} frames in {:.1f} s ({:.1f} fps), max gap {:.1f} ms, "
                  "GPU-ring wait {:.0f}%, title fps {}",
                  p.frames, span / 1e6, p.frames * 1e6 / span, p.max_gap / 1000.0,
                  100.0 * wait / span, base ? REX_LOAD_U32(0x838DC7B0) : 0u);
      p = PaceStats{};
      p.window_start = p.last = now;
      p.wait_at_start = g_wwe2k15_gpu_wait_us.load();
    }
  }
#if defined(__ANDROID__)
  Wwe2k15AndroidOnPresent();
#endif
}

// Game speed fix (from the WWE 2K16 Android port's frame_rate.cpp, "the same approach as the WWE 2K17 port by Xav",
// used with permission): the engine advances everything by the fixed step in its timing block (0x838DC7A8) once per
// frame (1/60 s), so below 60 FPS the game runs in slow motion and Automatic had to drop to its 30 FPS mode. With
// --wwe2k15_speed_fix the real frame time is measured once per guest present, clamped to 1/60..1/12 s, smoothed
// (ema += 0.3 * (dt - ema)) and written to the block's float fields: +28 step (s), +32 fps, +36 frame length (ms),
// +60 step*60, +64 1/(step*60). The integer fields (+8 rate, +40 ms) stay the game's. The first 30 frames are skipped,
// frames over 0.25 s (loading) are left out, and the fix switches itself off (logged) if the block does not hold the
// values expected for its rate.
REXCVAR_DEFINE_BOOL(wwe2k15_speed_fix, false, "WWE2K15",
                    "The game's time step follows the real frame time, so the game keeps its normal speed at any "
                    "frame rate (40-60 FPS instead of slow motion or a drop to 30)");

// 120 FPS for strong phones (the WWE 2K14 Android port's FRAME RATE 120, its step_rate.h: 120 game steps a second
// with the guest vblank at 120 Hz, real-time speed; BSD 3-Clause, docs/NOTICE_wwe2k14-recomp.txt). Only in a match:
// the game's sequence id [[0x838EEC68] + 0] + 48 == 9 (2K14 0x839400F8, mapped by 44 code sites), at its 60 rate,
// after 5 s of steady frames (2K14 saw a black arena when the end of the in-game load ran at 120, and 2K15 has no load
// window: any frame over 100 ms drops back to 60 and the 5 s count restarts). Boot, menus and loads stay at 60 (their
// frame-counted waits). The rate word stays 60 (the game's own 60 / 30 tests); the float step fields say 1/120 s, or
// with --wwe2k15_speed_fix the real frame time down to 1/120 s. Known limit (as in 2K14): things the game counts in
// frames (the match clock) run up to 2x fast.
REXCVAR_DEFINE_BOOL(wwe2k15_fps120, false, "WWE2K15",
                    "Matches at up to 120 FPS on strong phones (120 Hz screen), at real-time speed; menus stay at 60");

namespace wwe2k15::speed {

inline std::atomic<bool> g_fps120_active{false};
constexpr uint32_t kSequencePtr = 0x838EEC68;  // 2K14 0x839400F8: [[ptr] + 0] + 48 = the sequence id (9 = in game)

inline float LoadF(uint8_t* base, uint32_t a) {
  uint32_t w = REX_LOAD_U32(a);
  float f;
  std::memcpy(&f, &w, 4);
  return f;
}
inline void StoreF(uint8_t* base, uint32_t a, float f) {
  uint32_t w;
  std::memcpy(&w, &f, 4);
  REX_STORE_U32(a, w);
}
inline bool Near(float v, float e) { return std::fabs(v - e) <= std::fabs(e) * 0.02f; }

bool BlockLooksRight(uint8_t* base) {
  const uint32_t rate = REX_LOAD_U32(step30::kBlock + 8);
  if (rate != 60 && rate != 30 && rate != 50 && rate != 25) return false;
  const float step = 1.0f / float(rate);
  return Near(LoadF(base, step30::kBlock + 28), step) && Near(LoadF(base, step30::kBlock + 32), float(rate)) &&
         Near(LoadF(base, step30::kBlock + 36), step * 1000.0f) &&
         Near(LoadF(base, step30::kBlock + 60), step * 60.0f) &&
         Near(LoadF(base, step30::kBlock + 64), 1.0f / (step * 60.0f));
}

void LogBlock(uint8_t* base, const char* what) {
  std::string words;
  for (uint32_t off = 0; off <= 64; off += 4) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), " +%u=%08X(%g)", off, REX_LOAD_U32(step30::kBlock + off),
                  double(LoadF(base, step30::kBlock + off)));
    words += buf;
  }
  REXLOG_INFO("[wwe2k15][speed] {} timing block 0x{:08X}:{}", what, step30::kBlock, words);
}

// present_display_timing (android_gpu_profile.h) paces to present_target_fps: follow the game's rate word (60, or 30 in
// its 30 FPS mode), as the WWE 2K14 port's android_pace.h does.
void PublishTargetFps(uint8_t* base) {
#if defined(__ANDROID__)
  static uint32_t published = 0;
  if (g_fps120_active.load(std::memory_order_relaxed)) {  // Fps120OnFrame set 120
    published = 120;
    return;
  }
  const uint32_t rate = REX_LOAD_U32(step30::kBlock + 8);
  if (rate != published && rate >= 25 && rate <= 60) {
    published = rate;
    rex::cvar::SetFlagByName("present_target_fps", std::to_string(rate));
  }
#endif
}

inline void WriteStep(uint8_t* base, float step) {
  StoreF(base, step30::kBlock + 28, step);
  StoreF(base, step30::kBlock + 32, 1.0f / step);
  StoreF(base, step30::kBlock + 36, step * 1000.0f);
  StoreF(base, step30::kBlock + 60, step * 60.0f);
  StoreF(base, step30::kBlock + 64, 1.0f / (step * 60.0f));
}

void Fps120OnFrame(uint8_t* base) {
  static uint64_t last_ns = 0;
  static uint32_t steady = 0, last_seq = 0xFFFFFFFFu, seq_logs = 0;
  const bool on = REXCVAR_GET(wwe2k15_fps120);
  const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                       std::chrono::steady_clock::now().time_since_epoch()).count());
  const double dt = last_ns ? double(now_ns - last_ns) * 1e-9 : 1.0;
  last_ns = now_ns;
  auto valid = [](uint32_t a) { return a >= 0x40000000u && a < 0xE0000000u; };
  const uint32_t p1 = REX_LOAD_U32(kSequencePtr);
  const uint32_t p2 = valid(p1) ? REX_LOAD_U32(p1) : 0;
  const uint32_t seq = valid(p2) ? REX_LOAD_U32(p2 + 48) : 0;
  if (on && seq != last_seq && seq_logs < 40) {  // (lets a log confirm the sequence ids: 9 = in a match)
    ++seq_logs;
    REXLOG_INFO("[wwe2k15][fps120] game sequence {} -> {}", last_seq, seq);
  }
  last_seq = seq;
  // The timing block is checked before 120 turns on (once on, it holds our 1/120 step, not the game's 1/60).
  const bool block_ok = g_fps120_active.load(std::memory_order_relaxed) || REXCVAR_GET(wwe2k15_speed_fix) ||
                        BlockLooksRight(base);
  const bool in_match = on && seq == 9 && REX_LOAD_U32(step30::kBlock + 8) == 60 && block_ok;
  if (!in_match || dt > 0.1) steady = 0;
  else if (steady < 100000) ++steady;
  const bool want = in_match && (g_fps120_active.load(std::memory_order_relaxed) ? steady > 0 : steady >= 300);
  if (want != g_fps120_active.load(std::memory_order_relaxed)) {
    g_fps120_active.store(want, std::memory_order_relaxed);
    // 240 Hz, not 120 (phone log 2026-11-30, Poco F5): with a 120 Hz vblank a 12-14 ms frame waits for the second
    // vblank and the game stayed at exactly 60. At 240 Hz a frame waits at most 4 ms (about 70-80 FPS there); the
    // 120 cap below keeps a faster phone at 120 (Smooth's step follows the real frame time between 60 and 120).
    rex::cvar::SetFlagByName("gpu_vblank_rate_override_hz", want ? "240" : "0");
#if defined(__ANDROID__)
    rex::cvar::SetFlagByName("present_target_fps", want ? "120" : "60");
#endif
    if (!want) WriteStep(base, 1.0f / 60.0f);  // the game's own 60 step (Smooth rewrites it next frame anyway)
    REXLOG_INFO("[wwe2k15][fps120] {} (sequence {}, frame time {:.1f} ms)", want ? "120 FPS on: in a match" :
                "back to 60 FPS", seq, dt * 1000.0);
  }
  if (g_fps120_active.load(std::memory_order_relaxed)) {
    // The 120 cap: never two presents closer than 1/120 s (the vblank runs at 240 Hz).
    static uint64_t release_ns = 0;
    const uint64_t period_ns = 8333333;
    const uint64_t t = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                    std::chrono::steady_clock::now().time_since_epoch()).count());
    if (release_ns && t < release_ns + period_ns) {
      std::this_thread::sleep_for(std::chrono::nanoseconds(release_ns + period_ns - t));
      release_ns += period_ns;
    } else {
      release_ns = t;
    }
    if (!REXCVAR_GET(wwe2k15_speed_fix)) WriteStep(base, 1.0f / 120.0f);
  }
}

void OnFrame(uint8_t* base) {
  enum class State { kWaiting, kActive, kOff };
  static State state = State::kWaiting;
  static uint64_t frames = 0, last_ns = 0;
  static double ema = 1.0 / 60.0, log_sum = 0.0;
  static uint32_t log_count = 0;
  if (state == State::kOff || !REXCVAR_GET(wwe2k15_speed_fix)) return;
  const uint64_t now_ns = uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                       std::chrono::steady_clock::now().time_since_epoch()).count());
  const uint64_t prev_ns = last_ns;
  last_ns = now_ns;
  if (++frames < 30 || !prev_ns) return;
  if (state == State::kWaiting) {
    if (!BlockLooksRight(base)) {
      if (frames < 600) return;
      LogBlock(base, "not the expected values in the");
      REXLOG_WARN("[wwe2k15][speed] game speed fix OFF: the timing block does not match");
      state = State::kOff;
      return;
    }
    LogBlock(base, "game speed fix ON,");
    state = State::kActive;
  }
  const double dt = double(now_ns - prev_ns) * 1e-9;
  if (dt > 0.25) return;
  const double min_step = g_fps120_active.load(std::memory_order_relaxed) ? 1.0 / 120.0 : 1.0 / 60.0;
  ema += 0.3 * (std::clamp(dt, min_step, 1.0 / 12.0) - ema);
  const float step = float(ema);
  WriteStep(base, step);
  log_sum += dt;
  if (++log_count >= 900) {
    REXLOG_INFO("[wwe2k15][speed] step {:.2f} ms ({:.1f} fps), real frame avg {:.2f} ms over {} frames, game rate {}",
                ema * 1000.0, 1.0 / ema, log_sum * 1000.0 / log_count, log_count, REX_LOAD_U32(step30::kBlock + 8));
    log_sum = 0.0;
    log_count = 0;
  }
}

}  // namespace wwe2k15::speed

// Late-frame threshold (D3D library, sub_82BA4F98 = 2K14's sub_82CAA838, identical: r3 = device, r4 = percent in the
// low 7 bits). A frame that finishes later than this share of a refresh waits for the next one: at 60 FPS that turns a
// slightly late frame into a 33 ms hitch. With --wwe2k15_late_flip (default on) the threshold is 100 while the game
// runs at 60, so late frames show at once (the WWE 2K16 Android port's LATE_FLIP; at 30 the game's value stays, as
// there, because forcing it then gives uneven 38-44 FPS).
REXCVAR_DEFINE_BOOL(wwe2k15_late_flip, true, "WWE2K15",
                    "At 60 FPS a late frame is shown at once instead of waiting a whole refresh (fewer hitches)");
REX_EXTERN(__imp__sub_82BA4F98);
extern "C" REX_FUNC(sub_82BA4F98) {
  if (REXCVAR_GET(wwe2k15_late_flip) && REX_LOAD_U32(wwe2k15::step30::kBlock + 8) == 60) {
    ctx.r4.u32 = (ctx.r4.u32 & ~0x7Fu) | 100u;
  }
  __imp__sub_82BA4F98(ctx, base);
}

#if !defined(SVR_NATIVE_RENDERER)
#if defined(__ANDROID__)
void Wwe2k15TnPresentHook(PPCContext& ctx, uint8_t* base);  // tn_hooks.cpp: TRUE NATIVE's present hook (calls the game's)
#endif
extern "C" REX_FUNC(sub_82BADF20) {
  Wwe2k15OnGuestPresent(base);
  wwe2k15::speed::Fps120OnFrame(base);
  wwe2k15::speed::OnFrame(base);
  wwe2k15::speed::PublishTargetFps(base);
#if defined(__ANDROID__)
  Wwe2k15TnPresentHook(ctx, base);
#else
  __imp__sub_82BADF20(ctx, base);
#endif
}
#endif  // !SVR_NATIVE_RENDERER
