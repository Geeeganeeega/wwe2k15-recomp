// WWE 2K15: online revival. The same four changes as the player's online-revival default.xex (made for the base game,
// version 0x4), moved to the Title Update 4 code this port is generated from, so TU4 and every other fix stay:
//
//   1. the online server's address string (base 0x820517E8, TU4 0x82051718) "65.118.245.204" -> the revival server;
//   2. the server port (base 0x82959278, TU4 0x8295FE68 in sub_8295FD80): 7690 + n % 10 -> a fixed port (9350);
//      a one-line call inserted in the generated code (branch "generated", wwe2k15_recomp.166.cpp);
//   3. the server name lookup (base sub_82D98DE8, TU4 sub_82DA0CD0) replaced: the lookup object gets the server's
//      IPv4 address at +0x14C and state 6 at +0xC ("resolved"), as the mod does (the SDK's XNetDnsLookup always
//      fails, so without this the game never reaches any server);
//   4. the socket the game opens for it is marked insecure (SO_MARKINSECURE, base call site 0x82D90444, TU4
//      0x82D98324): not needed here, the SDK's sockets are plain host sockets and connect to any address.
//
//   --wwe2k15_online_revival=true            (default) use the revival server
//   --wwe2k15_online_server=159.203.95.231   its IPv4 address
//   --wwe2k15_online_port=9350               its port
#include "wwe2k15_pch.h"

#include <rex/cvar.h>
#include <rex/logging.h>

#include <cstdio>
#include <cstring>

#if !defined(_WIN32)
#include <sys/mman.h>
#include <unistd.h>
#endif

REXCVAR_DEFINE_BOOL(wwe2k15_online_revival, true, "WWE2K15",
                    "Online: use the revival server (the online-revival default.xex's changes, on TU4)");
REXCVAR_DEFINE_STRING(wwe2k15_online_server, "159.203.95.231", "WWE2K15", "Online: the revival server's IPv4 address");
REXCVAR_DEFINE_INT32(wwe2k15_online_port, 9350, "WWE2K15", "Online: the revival server's port");

namespace {

constexpr uint32_t kServerString = 0x82051718;  // TU4: "65.118.245.204" in a 16-byte slot

bool ServerAddress(uint32_t& ip) {
  unsigned a, b, c, d;
  const std::string s = REXCVAR_GET(wwe2k15_online_server);
  if (std::sscanf(s.c_str(), "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255 ||
      s.size() > 15)
    return false;
  ip = (a << 24) | (b << 16) | (c << 8) | d;
  return true;
}

void WriteServerString(uint8_t* base) {
  static int state = 0;  // 0 not yet, 1 written, 2 left alone (one thread at a time reaches it: the online menus)
  if (state) {
    return;
  }
  uint32_t ip;
  if (!ServerAddress(ip)) {
    REXLOG_WARN("[wwe2k15][online] bad wwe2k15_online_server address: revival server not used");
    state = 2;
    return;
  }
  char* slot = reinterpret_cast<char*>(base + kServerString);
  if (std::memcmp(slot, "65.118.245.204", 15) != 0) {
    REXLOG_WARN("[wwe2k15][online] the server address slot at {:08X} does not hold the expected text: left as is",
                kServerString);
    state = 2;
    return;
  }
  // The string is in the image's read-only data: make its host page writable first (it crashed without this).
#if !defined(_WIN32)
  const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
  const uintptr_t start = reinterpret_cast<uintptr_t>(slot) & ~(page - 1);
  const uintptr_t end = (reinterpret_cast<uintptr_t>(slot) + 16 + page - 1) & ~(page - 1);
  if (mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE) != 0) {
    REXLOG_WARN("[wwe2k15][online] could not make the server address writable: revival server not used");
    state = 2;
    return;
  }
#endif
  const std::string s = REXCVAR_GET(wwe2k15_online_server);
  std::memset(slot, 0, 16);
  std::memcpy(slot, s.data(), s.size());
  REXLOG_INFO("[wwe2k15][online] revival server {}:{}", s, REXCVAR_GET(wwe2k15_online_port));
  state = 1;
}

}  // namespace

// Called from the generated sub_8295FD80 (TU4 0x8295FE68) with the game's own port.
uint32_t wwe2k15_online_port(uint8_t* base, uint32_t port) {
  if (!REXCVAR_GET(wwe2k15_online_revival)) return port;
  WriteServerString(base);
  return static_cast<uint32_t>(REXCVAR_GET(wwe2k15_online_port)) & 0xFFFF;
}

// Server name lookup (TU4 sub_82DA0CD0, base sub_82D98DE8): replaced by a fixed answer, as in the mod.
REX_EXTERN(__imp__sub_82DA0CD0);
extern "C" REX_FUNC(sub_82DA0CD0) {
  uint32_t ip;
  if (!REXCVAR_GET(wwe2k15_online_revival) || !ServerAddress(ip)) {
    __imp__sub_82DA0CD0(ctx, base);
    return;
  }
  WriteServerString(base);
  REX_STORE_U32(ctx.r3.u32 + 0x14C, ip);
  REX_STORE_U32(ctx.r3.u32 + 0xC, 6);
}
