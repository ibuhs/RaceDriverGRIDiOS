// GRID, default.xex 0.0.0.1 (title 434D07FF, media 7AE72D76). Hooks into the translated
// code; every address belongs to that executable.

#include "racegrid_pch.h"

#include <sched.h>
#include <time.h>

#include <chrono>
#include <mutex>
#include <unordered_set>

#include <rex/logging/log_category.h>

#include "renderer_options.h"

using Clock = std::chrono::steady_clock;

static void SleepMicroseconds(long microseconds) {
  const timespec pause = {0, microseconds * 1000};
  nanosleep(&pause, nullptr);
}

// Direct3D's waits for the GPU (ring buffer space, fences, resources) call this check in a loop.
// Its pause of 32 db16cyc instructions, about 2,000 cycles on the console, translates to nothing,
// so a waiting thread would spin a whole core. A check that says "keep waiting" (1) yields for the
// first millisecond of a wait and then sleeps 0.1 ms. r3 is the wait record; checks more than 2 ms
// apart belong to different waits.
REX_EXTERN(__imp__sub_829725A0);
REX_HOOK_RAW(sub_829725A0) {
  thread_local u32 wait_record = 0;
  thread_local Clock::time_point wait_started;
  thread_local Clock::time_point last_check;
  const u32 record = ctx.r3.u32;
  __imp__sub_829725A0(ctx, base);
  if (ctx.r3.u32 == 0) {
    wait_record = 0;
    return;
  }
  const auto now = Clock::now();
  if (record != wait_record || now - last_check > std::chrono::milliseconds(2)) {
    wait_record = record;
    wait_started = now;
  }
  if (now - wait_started < std::chrono::milliseconds(1)) {
    sched_yield();
  } else {
    SleepMicroseconds(100);
  }
  last_check = Clock::now();
}

// Thread names. The game names its threads from outside (the SetThreadName exception through
// RaiseException, sub_8296A100). In the runtime a new thread stores its own first name before it
// enters guest code; when both happen at the same moment, the same string is freed twice and the
// app aborts. Names only serve debuggers, so one that arrives before the thread has reached its
// XAPI entry (sub_82972220) is dropped.
namespace {
std::mutex g_thread_lock;
std::unordered_set<u32> g_started_threads;
}  // namespace

// Both hosts call this at each start: thread IDs of an earlier start in the same process say nothing.
void racegrid::ResetGameFixes() {
  std::lock_guard guard(g_thread_lock);
  g_started_threads.clear();
}

REX_EXTERN(__imp__sub_82972220);
REX_HOOK_RAW(sub_82972220) {
  const u32 thread = REX_LOAD_U32(ctx.r13.u32 + 256);
  {
    std::lock_guard guard(g_thread_lock);
    g_started_threads.insert(REX_LOAD_U32(thread + 332));
  }
  __imp__sub_82972220(ctx, base);
}

REX_EXTERN(__imp__sub_8296A100);
REX_HOOK_RAW(sub_8296A100) {
  constexpr u32 kSetThreadName = 0x406D1388;
  if (ctx.r3.u32 == kSetThreadName && ctx.r6.u32 != 0 && REX_LOAD_U32(ctx.r6.u32) == 0x1000) {
    const u32 target = REX_LOAD_U32(ctx.r6.u32 + 8);
    if (target != ~u32{0}) {
      std::lock_guard guard(g_thread_lock);
      if (!g_started_threads.contains(target)) {
        return;
      }
    }
  }
  __imp__sub_8296A100(ctx, base);
}

// XContentCreateEx (user, drive name, content, flags, ...; the overlapped is on the caller's
// stack). With an overlapped the runtime opens the package after this has returned and reads the
// drive name only then, but the name may be in the caller's stack frame. So the call comes back
// when the package is open.
REX_EXTERN(__imp__sub_82964690);
REX_HOOK_RAW(sub_82964690) {
  constexpr u32 kPending = 997;
  const u32 overlapped = REX_LOAD_U32(ctx.r1.u32 + 84);
  __imp__sub_82964690(ctx, base);
  if (ctx.r3.u32 != kPending || overlapped == 0) {
    return;
  }
  const auto start = Clock::now();
  while (REX_LOAD_U32(overlapped) == kPending) {
    if (Clock::now() - start > std::chrono::seconds(60)) {
      REXLOG_WARN("XContentCreate did not finish in 60 s");
      break;
    }
    SleepMicroseconds(1000);
  }
}
