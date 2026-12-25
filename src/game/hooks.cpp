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
#include "../common/wide.h"
#include "app/app.h"
#include "core/log.h"
#include "kernel/memory.h"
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

// how many frames the game draws where the console drew one: 1 at the console's pace or below it
float g_frames_per_console_frame = 1;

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
    g_frames_per_console_frame = float(std::max(rate / 30, 1.0));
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

// Ropes and chains (object modifier type 0x14: links of a fixed length, moved by sub_0007F220 once a frame) follow the
// time step in their motion, but three amounts in them were set for 30 frames a second:
// - the damping (+0x20, a share of the speed) is taken off once a frame, so a swinging rope stopped too soon;
// - the pull that keeps the end below the prince's hands straight is multiplied by the time step (0x5AACF4 is its
//   strength), and the step comes in again when the pull moves the rope: the end whipped about, hardly held;
// - a push (sub_00082B70, once as the prince starts to sway the rope) is a force that lasts one frame, so a short
//   frame made it weak.
// Each is set here for the frames there are. At 30 frames a second or fewer nothing changes. The rate counts, not the
// time step, which the game also shortens for slow motion: that stays as on the console.
namespace {

void SetFloat(uint32_t va, float v) { std::memcpy(HostPtr(va), &v, 4); }

float GetFloat(uint32_t va) {
    float v;
    std::memcpy(&v, HostPtr(va), 4);
    return v;
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_0007F220);
X86_FUNC(sub_0007F220) {
    constexpr uint32_t kPull = 0x5AACF4;
    const float frames = g_frames_per_console_frame;
    const uint32_t rope = R32(R32(ctx.esp + 4) + 0xC);
    if (frames <= 1 || !rope) return __imp__sub_0007F220(ctx, base);
    const float damping = GetFloat(rope + 0x20), pull = GetFloat(kPull);
    if (damping > 0 && damping < 1) SetFloat(rope + 0x20, 1 - std::pow(1 - damping, 1 / frames));
    SetFloat(kPull, pull * frames);
    LOG_FIRST(1, "game: ropes set for %.1f frames to the console's one (damping %.3f)", frames, damping);
    __imp__sub_0007F220(ctx, base);
    SetFloat(rope + 0x20, damping);
    SetFloat(kPull, pull);
}

X86_EXTERN_FUNC(__imp__sub_00082B70);
X86_FUNC(sub_00082B70) {
    // the push is the caller's vector: scaled for the call and put back
    const uint32_t push = R32(ctx.esp + 4);
    float was[3];
    std::memcpy(was, HostPtr(push), sizeof(was));
    for (uint32_t i = 0; i < 3; i++) SetFloat(push + i * 4, was[i] * g_frames_per_console_frame);
    __imp__sub_00082B70(ctx, base);
    std::memcpy(HostPtr(push), was, sizeof(was));
}

// A multi-material (GRO type 4: {interface, references, count, sub-material pointers}) adds or drops a reference on
// each of its sub-materials by calling through the sub-material's interface: sub_003CBF60 adds, sub_003CBC90 drops.
// A report had the adding walk stop on an entry whose object began with a null interface (exception C0000005
// reading 00000020 under sub_0004A148, the copy of a game object, 3 s after a save): the game then calls through
// address 0 and is gone. Why such an entry exists is not known yet. Until it is, an entry that is no material is
// taken out of the list before the game walks it: that material is not drawn, and the log says what was there.
namespace {

constexpr uint32_t kDataBegin = 0x58C800, kDataEnd = 0x95A8DC;  // .data, where the interfaces are
constexpr uint32_t kMaterialsMax = 0x200;                       // the loader's own limit

bool Readable(uint32_t va, uint32_t bytes) {
    return va >= 0x10000 && mem::IsCommitted(va) && mem::IsCommitted(va + bytes - 1);
}

// an object of the engine begins with a pointer to its interface, which begins with its type
bool IsObject(uint32_t va) {
    if (!Readable(va, 8)) return false;
    uint32_t i = R32(va);
    return i >= kDataBegin && i + 0x2C <= kDataEnd && R32(i) < 0x100;
}

void DropBrokenSubMaterials(const char* what, const X86Context& ctx) {
    uint32_t mm = R32(ctx.esp + 4);
    if (!IsObject(mm) || !Readable(mm, 0x14) || R32(R32(mm)) != 4) return;
    uint32_t count = R32(mm + 8), list = R32(mm + 0xC);
    if (!count) return;
    if (count > kMaterialsMax || !Readable(list, count * 4)) {
        LOGE("game: multi-material %08X, %s: %u sub-materials at %08X is no list. Taken as empty", mm, what, count, list);
        LogGuestStack("broken multi-material", ctx);
        W32(mm + 8, 0);
        return;
    }
    for (uint32_t n = 0; n < count; n++) {
        uint32_t sub = R32(list + n * 4);
        if (!sub || IsObject(sub)) continue;
        uint32_t head[4] = {};
        if (Readable(sub, sizeof(head))) std::memcpy(head, HostPtr(sub), sizeof(head));
        LOGE("game: multi-material %08X (%u references, %u sub-materials), %s: entry %u is %08X, which is no material "
             "(%08X %08X %08X %08X). Left out",
             mm, R32(mm + 4), count, what, n, sub, head[0], head[1], head[2], head[3]);
        LogGuestStack("broken sub-material", ctx);
        W32(list + n * 4, 0);
    }
}

}  // namespace

X86_EXTERN_FUNC(__imp__sub_003CBF60);
X86_FUNC(sub_003CBF60) {
    DropBrokenSubMaterials("adding a reference", ctx);
    __imp__sub_003CBF60(ctx, base);
}

X86_EXTERN_FUNC(__imp__sub_003CBC90);
X86_FUNC(sub_003CBC90) {
    DropBrokenSubMaterials("dropping a reference", ctx);
    __imp__sub_003CBC90(ctx, base);
}

// sub_000C5130 draws a 2D picture given as fractions of the screen (the red seal behind the main menu, the medallion
// of the pause menu). With the game's widescreen switch set (0x945678, see src/common/menu.cpp) it narrows the
// picture to 3/4 about its own centre. The port already narrows all the game's 2D about the centre of the screen
// (State::squeeze_x), so these pictures were narrowed twice and a circle became an oval. The switch reads as off
// while this draws: the picture then gets the one narrowing everything else gets.
X86_EXTERN_FUNC(__imp__sub_000C5130);
X86_FUNC(sub_000C5130) {
    auto* wide = static_cast<uint8_t*>(HostPtr(0x945678));
    uint8_t was = *wide;
    *wide = 0;
    __imp__sub_000C5130(ctx, base);
    *wide = was;
}

// sub_00031510 fills the game's console description at 0x93F64C when the program starts: +0x10 whether the console
// is a PAL one, +0x04 the language, as the game numbers it (0 english, 1 french, 2 spanish, 3 italian, 4 german,
// 5 dutch). It takes the language from the console's setting, and on an NTSC console, which the runtime is, only
// french and spanish: every other setting is english. All six languages are on the disc, so the language chosen in
// the Recomp panel goes in here directly and the console stays as it is.
X86_EXTERN_FUNC(__imp__sub_00031510);
X86_FUNC(sub_00031510) {
    uint32_t info = ctx.esi;
    __imp__sub_00031510(ctx, base);
    uint32_t language = app::Get().language;
    if (language > 5) language = 0;  // a language the panel lists and the game does not have: english
    std::memcpy(HostPtr(info + 4), &language, 4);
    LOG_FIRST(1, "game: language %u", language);
}

// ---- the features shared by the three ports (src/common/extras.h, src/common/wide.h)
namespace extras {
static bool Centred(uint32_t slot) { return slot >= 0x19 && slot <= 0x1D; }
const Game kGame = {
    .view = 0x91F1B8, .cam = 0xE0, .held = 0x91EF5C, .playing = 0x91EC84, .loop = 0x59A4BC,
    .slots = 64, .centred = Centred, .stretched = false, .edge = 288, .margin = 0, .stick_from = 0.45f,
};
const WideGame kWide = {.flag = 0x945678, .shapes = 0x5A2978, .hud_angle = 0x586E94, .hud_scale = 0x586E90};
}  // namespace extras

// The original of a hook as a function to pass on. Not its address: on Linux that is empty here, as the functions of
// the game code library are found when first called, after the library is loaded.
#define ORIGINAL(name) [](X86Context& c, uint8_t* b) { __imp__##name(c, b); }

// sub_00056BD0 sets a view up for drawing: the camera at edi is copied into the view, then its projection is set
X86_EXTERN_FUNC(__imp__sub_00056BD0);
X86_FUNC(sub_00056BD0) { extras::SetUpView(ctx, base, ctx.edi, ORIGINAL(sub_00056BD0)); }
// the projection, the camera at [esp+4], and the culling planes, the camera in esi
X86_EXTERN_FUNC(__imp__sub_000C3310);
X86_FUNC(sub_000C3310) { extras::Project(ctx, base, ORIGINAL(sub_000C3310)); }
X86_EXTERN_FUNC(__imp__sub_00397AF0);
X86_FUNC(sub_00397AF0) { extras::Planes(ctx, base, ORIGINAL(sub_00397AF0)); }

// sub_00031AF0 runs once a frame while a film plays, and asks sub_000D60F0 (button in ecx, pad in edx) whether A or
// Start was pressed, or B in the films seen from the game's extras. With "Hold to skip films" the answer is whether
// one was held long enough.
X86_EXTERN_FUNC(__imp__sub_00031AF0);
X86_FUNC(sub_00031AF0) {
    extras::MovieFrame();
    __imp__sub_00031AF0(ctx, base);
}
X86_EXTERN_FUNC(__imp__sub_000D60F0);
X86_FUNC(sub_000D60F0) {
    const uint32_t asked_from = R32(ctx.esp);
    if (extras::g_hold_to_skip && (asked_from == 0x31CE5 || asked_from == 0x31CF5 || asked_from == 0x31D0B)) {
        Return(ctx, extras::SkipAnswer() ? 1 : 0, 0);
        return;
    }
    __imp__sub_000D60F0(ctx, base);
}

// sub_003B6370 draws the HUD: 64 elements at +0x14 of the group in its first argument
X86_EXTERN_FUNC(__imp__sub_003B6370);
X86_FUNC(sub_003B6370) {
    if (R32(ctx.esp + 4)) extras::DrawHud(ctx, 0x3B41D0);
    else __imp__sub_003B6370(ctx, base);
}

// the level is loaded, and the main thread waits for the loading screen's thread to end
X86_EXTERN_FUNC(__imp__sub_000BE2D0);
X86_FUNC(sub_000BE2D0) { extras::LoadingDone(ctx, base, ORIGINAL(sub_000BE2D0)); }

// a stick as the scripts read it, -1 to 1 across and up, to [esi]
X86_EXTERN_FUNC(__imp__sub_000D5760);
X86_FUNC(sub_000D5760) { extras::StickValue(ctx, base, ctx.esi, 0x5E339C, ORIGINAL(sub_000D5760)); }

// sub_002F1D30 wears out the weapon the prince (esi) strikes with, by the weapon's +0x144, and drops it once nothing of
// its +0x18 is left. A mod that makes weapons last (game_info.cpp) has it take nothing.
extern bool g_weapons_last;
X86_EXTERN_FUNC(__imp__sub_002F1D30);
X86_FUNC(sub_002F1D30) {
    auto vars = [](uint32_t object) { return R32(R32(R32(object + 0x18) + 4) + 0x48); };
    const uint32_t weapon = g_weapons_last ? R32(vars(ctx.esi) + 0x1358) : 0;
    if (!weapon) return __imp__sub_002F1D30(ctx, base);
    const uint32_t wear = vars(weapon) + 0x144, was = R32(wear);
    W32(wear, 0);
    __imp__sub_002F1D30(ctx, base);
    W32(wear, was);
    LOG_FIRST(3, "mods: a weapon struck and took no wear");
}
