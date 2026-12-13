// Hooks for default.xbe. A strong definition replaces the recompiled function at that address, and
// __imp__sub_XXXXXXXX reaches the original.
#include <chrono>
#include <cmath>
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include <mutex>

#include "../common/game_menu.h"
#include "../common/menu.h"
#include "app/app.h"
#include "core/log.h"
#include "xdk/d3d8.h"
#include "xdk/hle.h"

using namespace kernel;

namespace {

// guest code lives in .text and the library sections that follow it
bool IsCodeVa(uint32_t va) { return va >= 0x12000 && va < 0x54B2E0; }

// The guest stack holds return addresses between locals: list the plausible ones, nearest first. Tail calls drop
// frames from the host stack, this does not lose them.
void LogGuestStack(const char* what, const X86Context& ctx) {
    char line[1024];
    int n = 0;
    for (uint32_t i = 0; i < 0x400 && n < 900; i += 4) {
        uint32_t v = R32(ctx.esp + i);
        if (IsCodeVa(v)) n += std::snprintf(line + n, sizeof(line) - n, " %06X", v);
    }
    LOGW("%s: esp %08X, code addresses on the guest stack:%s", what, ctx.esp, line);
}

}  // namespace

// Xbox Live UI setup, run when XOnlineStartup succeeds: opens d:\media\pop5.ttf, then builds the UIX engine from
// d:\media\pop5.uix (sub_003F211E) and treats a failure as a damaged disc. The UIX engine does not come up on the
// host yet (TODO: find out why), and Xbox Live is gone anyway: report "no Live UI", which the game handles (it is what
// happens on a console where XOnlineStartup fails).
X86_FUNC(sub_00030510) {
    LOGI("game: Xbox Live UI setup skipped");
    ctx.eax = 0;
    ctx.esp += 4;  // ret
}

// The game's fatal error screen ("there is a problem with the disc"): draws once, then spins forever. Many checks
// jump here, so say which one did.
X86_EXTERN_FUNC(__imp__sub_000BDF10);
X86_FUNC(sub_000BDF10) {
    LogGuestStack("fatal disc error screen", ctx);
    __imp__sub_000BDF10(ctx, base);
}

// D3DDevice_UpdateOverlay(surface, src rect, dst rect, enable colour key, colour key): the loading thread shows
// d:\video\30fps\LoadIn*.bik through the YUY2 video overlay while the main thread loads. The runtime has no overlay
// yet and the original writes the video hardware's registers. TODO: show the overlay surface; for now loading
// screens keep the last frame the game drew.
X86_FUNC(sub_0049E780) {
    LOG_FIRST(1, "game: D3DDevice_UpdateOverlay is not shown yet (loading screen movie)");
    ctx.eax = 0;
    ctx.esp += 4 + 5 * 4;  // ret 20
}

// D3DDevice_SetVertexShaderInputDirect(D3DVERTEXATTRIBUTEFORMAT*, stream count, D3DSTREAM_INPUT*), which the Jade
// renderer uses for all world geometry: the attribute format (16 x {stream, offset, D3DVSDT type}) and these streams
// replace the vertex shader's declaration and SetStreamSource until it is called with a null format. The original
// only writes the hardware's vertex array registers, so the runtime is told here; it still runs for its buffer
// reference counts.
X86_EXTERN_FUNC(__imp__sub_00494280);
X86_FUNC(sub_00494280) {
    uint32_t vaf = R32(ctx.esp + 4), count = R32(ctx.esp + 8), streams = R32(ctx.esp + 12);
    {
        std::lock_guard<std::recursive_mutex> lock(d3d::Lock());
        gpu::State& s = d3d::State();
        s.input_on = vaf != 0;
        if (vaf) {
            s.input_streams = {};
            for (uint32_t i = 0; i < count && i < 16; i++) {
                uint32_t e = streams + i * 12;
                s.input_streams[i] = {R32(e), R32(e + 4), R32(e + 8)};
            }
            for (uint32_t r = 0; r < 16; r++) {
                uint32_t e = vaf + r * 16;
                uint32_t stream = R32(e), type = R32(e + 8) & 0xFF;
                bool used = type && type != 0x02 && stream < count && stream < 16;
                s.input_layout[r] = {used ? int(stream) : -1, R32(e + 4), used ? type : 0};
            }
        }
    }
    __imp__sub_00494280(ctx, base);
}

// Starts an Xbox Live UI feature (0 none, 1 silent sign-in on START, 2 with an account) on the UIX engine at
// this + 0x2AC, which sub_00030510 above never creates. Do what the original does when the engine refuses: keep its
// bookkeeping, set the failed flag at this + 0x2BC, return an error. `this` comes in esi.
X86_FUNC(sub_00030B30) {
    uint32_t self = ctx.esi, mode = R32(ctx.esp + 4);
    LOG_FIRST(4, "game: Xbox Live UI feature %u not started", mode);
    W32(self + 0xA0, mode <= 2 ? mode : 1);
    if (mode == 1 || mode == 2) W32(self + 0x14, 1);
    W32(self + 0x2BC, 1);
    ctx.eax = 0x80004005;  // E_FAIL
    ctx.esp += 4 + 4;      // ret 4
}

// Requests a movie: name in eax, flags on the stack, played by the main loop until 0x91EC84 (playing) clears.
// The three logo movies at boot (Ubisoft, Ubisoft Montreal, the ratings logo) are dropped here, so whoever asked
// sees a movie that has already ended. "Skip intro videos" in the recomp settings (skip_intros) turns this off.
X86_EXTERN_FUNC(__imp__sub_000316F0);
X86_FUNC(sub_000316F0) {
    bool keep = !menu::Opt().skip_intros;
    char name[64] = {};
    for (size_t i = 0; i + 1 < sizeof(name); i++) {
        char c = static_cast<const char*>(HostPtr(ctx.eax))[i];
        if (!c) break;
        name[i] = char(std::toupper(static_cast<unsigned char>(c)));
    }
    bool intro = std::strstr(name, "UBISOFT.BIK") || std::strstr(name, "UBIMTL.BIK") || std::strstr(name, "LOGORP.BIK");
    // the long story movie a new game opens with has a setting of its own (skip_opening_cinematic)
    if (std::strstr(name, "CINE0100.BIK")) intro = true, keep = !menu::Opt().skip_opening;
    // testing: POPWW_SKIP_MOVIES drops every movie, the story's too
    static const bool all = std::getenv("POPWW_SKIP_MOVIES") != nullptr;
    if (all) intro = true, keep = false;
    if (intro && !keep) {
        LOGI("game: movie %s skipped", name);
        // what the original does with the folder of the request: sub_00031810 names one (0x91ED08, "CINE") and
        // flags it (0x91EC80) for the request that follows; left set, the next movie would be looked for there
        if (R32(0x91EC80)) W32(0x91EC80, 0);
        else W32(0x91ED08, 0);
        ctx.eax = 1;
        ctx.esp += 4;  // ret, the caller pops its arguments
        return;
    }
    __imp__sub_000316F0(ctx, base);
}

// Loads the menu packages (D:\Menu) the first time a page is asked for. Before it does, the Options page gets its
// Recomp entry: see game_menu.
X86_EXTERN_FUNC(__imp__sub_00016D50);
X86_FUNC(sub_00016D50) {
    static std::once_flag once;
    std::call_once(once, game_menu::Install);
    __imp__sub_00016D50(ctx, base);
}

// ---- the game's time step follows the real frame time
// sub_000DA5F0 runs once a frame and sets the engine's time step (0x952CF8, microseconds; 0x84266C, seconds). In menus
// the step is measured. During play the game sets 0x91EF38 and the step is fixed instead: 1 / (the float at 0x945674,
// the screen's 60, halved), so 1/30 s whatever the frame took, and the game would run as many times faster as the PC
// draws more than 30 frames a second. Here that float is set before each call so the fixed step is the time the last
// frame took: a whole number of frames a second (all that code can express), the rounding carried to the next frame.
// With that the game no longer needs the console's 30 frames a second, so the runtime's hold on it is lifted and the
// frame rate cap of the settings decides. POPWW_FIXED_STEP=1 leaves the console's step and pace.
namespace {

// true for the frame that begins a new 1/30 s of game time: every frame at the console's pace
bool g_picture_tick = true;

void StepPictureClock() {
    static float time = 0;
    float step;
    std::memcpy(&step, HostPtr(0x84266C), 4);  // the step just set, in seconds
    if (!(step > 0)) step = 0;
    constexpr float kPicture = 1.0f / 30;
    time += std::min(step, kPicture);
    g_picture_tick = time >= kPicture - 1e-4f;
    if (g_picture_tick) time = std::max(time - kPicture, 0.0f);
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_000DA5F0);
X86_FUNC(sub_000DA5F0) {
    static const bool fixed = std::getenv("POPWW_FIXED_STEP") != nullptr;
    if (fixed) return __imp__sub_000DA5F0(ctx, base);
    using clock = std::chrono::steady_clock;
    static clock::time_point last{};
    static double smooth = 1.0 / 30, carry = 0;
    const clock::time_point now = clock::now();
    double took = last.time_since_epoch().count() ? std::chrono::duration<double>(now - last).count() : 1.0 / 30;
    last = now;
    took = std::min(std::max(took, 1.0 / 1000), 1.0 / 15);  // a slow frame slows the game, as on the console
    // the measured time wobbles by a fraction of a millisecond around the screen's steady frames: smoothed, or the
    // motion would wobble with it; a real change of rate is taken at once
    if (std::fabs(took - smooth) > smooth * 0.4) smooth = took;
    else smooth += (took - smooth) * 0.1;
    const double want = smooth + carry * 0.05;
    const double rate = std::min(std::max(std::round(1.0 / want), 15.0), 1000.0);
    carry = std::min(std::max(carry + took - 1.0 / rate, -0.1), 0.1);
    app::SetGameRate(0);
    uint32_t screen = R32(0x945674);
    const float twice = float(rate * 2);
    std::memcpy(HostPtr(0x945674), &twice, 4);
    LOG_FIRST(1, "game: the time step follows the frame time (first: 1/%.0f s)", rate);
    __imp__sub_000DA5F0(ctx, base);
    W32(0x945674, screen);
    StepPictureClock();
}

// The particle update (sub_0039F5F0) moves each particle by the time that passed, but turns a sprite to the next
// picture of its sheet by calls: a count per particle gains 120 a call, and at the emitter's delay the picture
// changes, at once with no delay. That was 30 calls a second; here it is one a frame, and the flames of the ship
// flickered through their pictures several times too fast. The hook sits at the head of that block (0x39FAAC) and
// skips it (to 0x39FC09) except on the frames that begin a new 1/30 s of game time, where it runs as on the console.
bool ParticlePictureHeld(X86Context&, uint8_t*) { return !g_picture_tick; }
