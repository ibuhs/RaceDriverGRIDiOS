// Engine commands for the macOS build only; the iOS app does not contain them.
//
// "cmd ai" in the input script (input_script.cpp) hands the player's car to the game's own drivers, as the
// game does itself once the player has finished a race. A script can then play whole races, which records
// the shaders of a track without anyone at the controls. The request waits until a race runs and is carried
// out when the game reads the controller, on the game's own thread. Once per race: asking again builds a new
// driver while the game's worker threads may still use the old one (GRID 2 crashed that way).
//
// Addresses belong to default.xex 0.0.0.1 (title 434D07FF, media 7AE72D76).

#include "racegrid_pch.h"

#include <atomic>
#include <cstdio>
#include <string>

REX_EXTERN(__imp__sub_829644F8);  // XInputGetState
REX_EXTERN(__imp__sub_82291580);  // constructor of every state of the game's flow graph (state, context, name)
REX_EXTERN(sub_823EFF20);         // the work of StateNetPlayerAIControlled (state, on)

namespace {
std::atomic<bool> g_ai{false};
std::atomic<uint32_t> g_context{0};
}  // namespace

REX_HOOK_RAW(sub_82291580) {
  g_context = ctx.r4.u32;
  __imp__sub_82291580(ctx, base);
}

REX_HOOK_RAW(sub_829644F8) {
  __imp__sub_829644F8(ctx, base);
  static uint32_t polls = 0;
  if (++polls % 30 != 0 || !g_ai || !g_context) return;
  const PPCContext saved = ctx;
  ctx.r1.u32 -= 0x200;
  const uint32_t state = ctx.r1.u32 + 0x100;  // stands in for the state: only its context is read
  REX_STORE_U32(state + 4, g_context);
  ctx.r3.u64 = state;
  ctx.r4.u64 = 1;
  sub_823EFF20(ctx, base);
  const bool done = ctx.r3.u32 & 0xFF;
  ctx = saved;
  if (done) g_ai = false;
  if (done) printf("command: ai: the game drives\n");
}

void RunEngineCommand(const std::string& text) {
  if (text == "ai") {
    g_ai = true;
  } else {
    printf("command: unknown: %s\n", text.c_str());
  }
}
