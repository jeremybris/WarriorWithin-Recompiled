#include "watchdog.h"

#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

#ifndef POPWW_VERSION
#define POPWW_VERSION "unknown"
#endif

namespace watchdog {

namespace {

std::atomic<uint64_t> g_frames{0};

// The longest the game shows nothing on its own is a level load, a few seconds. Well past that with no frame it is
// taken for frozen: said once in the log with every guest thread's stack, as F3 writes them, so a report of a freeze
// carries where it stopped. Nothing is ended: a slow load goes on and the log says when frames came back.
constexpr int kFrozenSeconds = 20;

void Watch() {
    using clock = std::chrono::steady_clock;
    uint64_t seen = 0;
    clock::time_point last = clock::now();
    bool told = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const uint64_t frames = g_frames.load(std::memory_order_relaxed);
        const clock::time_point now = clock::now();
        const HWND window = static_cast<HWND>(app::Window());
        // before the first frame the game code may still be building; a minimized window is shown no frames
        if (frames != seen || !frames || (window && IsIconic(window))) {
            if (told && frames != seen)
                LOGW("watchdog: frames again after %.0f s", std::chrono::duration<double>(now - last).count());
            if (frames != seen) told = false;
            seen = frames;
            last = now;
            continue;
        }
        if (told || now - last < std::chrono::seconds(kFrozenSeconds)) continue;
        told = true;
        LOGW("watchdog: no frame for %d s, the game may be frozen; its threads:", kFrozenSeconds);
        for (auto& t : kernel::Threads())
            if (t->ctx) {
                LOGW("thread %X", t->id);
                kernel::LogGuestStack(*t->ctx, 32);
            }
        logx::Flush();
    }
}

}  // namespace

void Init() {
    LOGR("Port: WarriorWithin-Recompiled v%s", POPWW_VERSION);
    std::thread(Watch).detach();
}

void Frame() { g_frames.fetch_add(1, std::memory_order_relaxed); }

}  // namespace watchdog
