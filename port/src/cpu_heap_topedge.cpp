// WWE 2K15 - game bug fix: the free block the game's top-down CYMem search misreads.
// Ported from Jarrod's wwe2k14-recomp (src/cpu_heap_topedge.h, BSD-3-Clause). The logic and why are in cpu_heap_topedge_core.h.
//
// sub_82B30850 (TU4; base 82B28E10; Jarrod's 2K14 address 82C2F3E0) is the top-down search of the game's CYMem heaps. Its unsigned fit
// test reads an empty free block on a heap's last cell as fitting any request, and carves the new block inside the live block below.
// The hook keeps that block out of the search. When the heap does not end that way the original runs untouched.
// Same function in 2K15: every compared instruction matched Jarrod's (docs/PORTING_PLAN.md, 2026-12-04).
// The heap's lock is NOT entered here: the only caller (sub_82B30A18) holds the lock of the heap it read, which is the heap read here.
// --wwe2k15_heap_topedge_fix=false: off (the game's own search).
#include "generated/default/wwe2k15_init.h"

#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging/macros.h>

#include "cpu_heap_topedge_core.h"

REXCVAR_DEFINE_BOOL(wwe2k15_heap_topedge_fix, true, "WWE2K15",
                    "Keep a heap's empty top cell out of the game's top-down memory search (stops a block being carved inside a live one)");

REX_EXTERN(__imp__sub_82B30850);  // top-down search (r3 = 16-byte units, r4 = tag) -> r3 block or 0
REX_EXTERN(sub_82B2ED30);         // the current thread's heap id -> r3

namespace {

// Data addresses of TU4 (Jarrod's 2K14 address - 0x4F1490; the code that uses them matches, 6 of 6 reference counts equal).
constexpr uint32_t kHeapTablePtr = 0x838DEB54u;  // [this] = the heap descriptors (2K14: 0x8392FFE4)
constexpr uint32_t kDescStride = 36;
constexpr uint32_t kHeapSlots = 64;

uint32_t Ld32(uint8_t* base, uint32_t addr) {
  uint32_t v;
  std::memcpy(&v, base + addr, 4);
  return __builtin_bswap32(v);
}
void St32(uint8_t* base, uint32_t addr, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + addr, &v, 4);
}

thread_local uint32_t t_hidden_start = 0;
thread_local uint32_t t_hidden_cells = 0;

}  // namespace

extern "C" REX_FUNC(sub_82B30850) {
  namespace te = wwe2k15::cpu_heap_topedge;
  t_hidden_start = 0;
  if (REXCVAR_GET(wwe2k15_heap_topedge_fix)) {
    const uint64_t r3 = ctx.r3.u64, r4 = ctx.r4.u64, r5 = ctx.r5.u64, lr = ctx.lr;
    sub_82B2ED30(ctx, base);  // the heap the original will search: the same call it makes first
    const uint32_t heap = ctx.r3.u32;
    ctx.r3.u64 = r3, ctx.r4.u64 = r4, ctx.r5.u64 = r5, ctx.lr = lr;
    const uint32_t table = Ld32(base, kHeapTablePtr);
    if (table && heap < kHeapSlots) {
      const uint32_t d = table + kDescStride * heap, start = Ld32(base, d), end = Ld32(base, d + 4);
      if (start && end > start) {
        const uint32_t n = (end - start) >> 4;
        uint32_t pred = 0;
        if (te::TopCellFree([&](uint32_t a) { return Ld32(base, a); }, start, n, &pred)) {
          static std::atomic<uint32_t> logged{0};
          if (logged.fetch_add(1) < 4)
            REXLOG_INFO("[heap] heap {}: its last cell is an empty free block, which the top-down search would fit to a {}-cell "
                        "request; the search skips it ({})",
                        heap, ctx.r3.u32, pred ? "other free blocks searched" : "no other free block: 0");
          if (!pred) {
            ctx.r3.u64 = 0;  // the heap's only free block is its empty top cell: nothing fits
            return;
          }
          te::Hide([&](uint32_t a, uint32_t v) { St32(base, a, v); }, start, n, pred);
          t_hidden_start = start, t_hidden_cells = n;
        }
      }
    }
  }
  __imp__sub_82B30850(ctx, base);
  if (t_hidden_start) {
    const uint32_t start = t_hidden_start, n = t_hidden_cells;
    t_hidden_start = 0;
    const uint64_t r3 = ctx.r3.u64, lr = ctx.lr;
    if (!te::Restore([&](uint32_t a) { return Ld32(base, a); }, [&](uint32_t a, uint32_t v) { St32(base, a, v); }, start, n))
      REXLOG_WARN("[heap] heap at 0x{:08X}: the free list did not walk after the top-down search; its empty top cell was left unlinked", start);
    ctx.r3.u64 = r3, ctx.lr = lr;
  }
}
