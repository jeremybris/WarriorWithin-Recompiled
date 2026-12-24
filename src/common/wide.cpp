// See wide.h. The same file in the ports of Warrior Within and The Two Thrones.
#include "wide.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <imgui.h>

#include "app/app.h"
#include "core/log.h"
#include "gpu/backend.h"
#include "kernel/kernel.h"
#include "xdk/movie_end.h"

using kernel::R32;

namespace extras {

namespace {

float RF(uint32_t va) {
    float f;
    std::memcpy(&f, kernel::HostPtr(va), 4);
    return f;
}
void WF(uint32_t va, float f) { std::memcpy(kernel::HostPtr(va), &f, 4); }

}  // namespace

bool g_fast_loading = true;

float Wider() { return std::max(app::FrameAspect() / (4.0f / 3.0f), 1.0f); }

void WideFrame(bool fill) {
    float aspect = 16.0f / 9.0f;
    if (fill) {
        const app::Mode m = app::Output();
        if (m.height) aspect = std::clamp(float(m.width) / float(m.height), 1.5f, kWidest);
    }
    app::g_wide_aspect = aspect;
    // the films are made for 4:3 and 16:9, and shown on anything else they would be stretched
    app::g_film_aspect = R32(kGame.playing) ? 16.0f / 9.0f : 0.0f;
}

void Project(X86Context& ctx, uint8_t* base, X86Func* original) {
    const float wider = Wider();
    if (wider <= 1.001f) return original(ctx, base);
    // the HUD's own scale at 16:9, made for the game's angle, for this one: that of 4:3
    WF(kWide.hud_angle, 0.5f);
    WF(kWide.hud_scale, 320.0f);
    const uint32_t cam = R32(ctx.esp + 4), view = R32(kGame.view);
    const int32_t shape = int32_t(R32(view + 0xD4));
    const uint32_t shape_at = shape > 0 && shape < 8 ? kWide.shapes + uint32_t(shape) * 4 : view + 0xC0;
    auto* flag = static_cast<uint8_t*>(kernel::HostPtr(kWide.flag));
    const uint8_t was = *flag;
    const float angle = RF(cam + 0x0C), own_shape = RF(shape_at);
    *flag = 0;
    WF(cam + 0x0C, WidenAngle(angle, wider));
    WF(shape_at, own_shape / wider);
    original(ctx, base);
    *flag = was;
    WF(cam + 0x0C, angle);
    WF(shape_at, own_shape);
    LOG_FIRST(1, "wide: the view is %.3f times as wide as at 4:3 (angle %.3f to %.3f)", wider, angle, WidenAngle(angle, wider));
}

void Planes(X86Context& ctx, uint8_t* base, X86Func* original) {
    const float wider = Wider();
    const uint32_t cam = ctx.esi;
    if (wider <= 1.001f || !(R32(cam) & 1)) return original(ctx, base);
    auto* flag = static_cast<uint8_t*>(kernel::HostPtr(kWide.flag));
    const uint8_t was = *flag;
    const float angle = RF(cam + 0x0C);
    *flag = 0;
    WF(cam + 0x0C, WidenAngle(angle, wider));
    original(ctx, base);
    *flag = was;
    WF(cam + 0x0C, angle);
}

// ---- the settings panel

namespace {

std::atomic<bool> g_back{false};
std::atomic<int> g_turn{0};
uint32_t g_page = 0;

bool Percent(const char* label, uint32_t& value, uint32_t lo, uint32_t hi, uint32_t step) {
    int at = int(std::clamp(value, lo, hi) / step);
    char text[16];
    std::snprintf(text, sizeof(text), "%u%%%%", uint32_t(at) * step);
    if (!ImGui::SliderInt(label, &at, int(lo / step), int(hi / step), text, ImGuiSliderFlags_NoInput)) return false;
    value = std::clamp(uint32_t(at) * step, lo, hi);
    return true;
}

}  // namespace

constexpr uint32_t kFastest = 100;  // the scripts of these two games hold the camera to its own speed

bool CameraRows() {
    bool changed = Percent("Field of view", g_fov, kFovMin, kFovMax, 5);
    ImGui::TextDisabled("How much the camera takes in: 100%% is the game's own view");
    changed |= Percent("Camera speed left/right", g_speed_x, kSpeedMin, kFastest, 5);
    changed |= Percent("Camera speed up/down", g_speed_y, kSpeedMin, kFastest, 5);
    ImGui::TextDisabled("100%% is the game's own, and the fastest its camera turns");
    changed |= ImGui::Checkbox("Invert camera left/right", &g_invert_x);
    changed |= ImGui::Checkbox("Invert camera up/down", &g_invert_y);
    return changed;
}

bool HudRows() {
    static const char* const kPlaces[] = {"Screen edges", "Centred (4:3)"};
    int place = int(std::min(g_hud_place, 1u));
    bool changed = ImGui::Combo("HUD layout", &place, kPlaces, 2);
    g_hud_place = uint32_t(place);
    ImGui::TextDisabled("On a wide screen: at its edges, or where a 4:3 screen has it");
    changed |= Percent("HUD size", g_hud_size, kHudMin, kHudMax, 5);
    return changed;
}

void LoadingDone(X86Context& ctx, uint8_t* base, X86Func* original) {
    using clock = std::chrono::steady_clock;
    const clock::time_point asked = clock::now();
    bink::g_loaded = g_fast_loading;
    original(ctx, base);
    bink::g_loaded = false;
    LOGR("loading screen closed %.2f s after the level was loaded", std::chrono::duration<double>(clock::now() - asked).count());
}

bool FilmRows() {
    bool changed = ImGui::Checkbox("Hold to skip films", &g_hold_to_skip);
    ImGui::TextDisabled("Hold A, B or Start to skip any film. Off: a press skips those the game lets you");
    changed |= ImGui::Checkbox("Fast loading", &g_fast_loading);
    ImGui::TextDisabled("A loading screen closes once the level is loaded. Off: when its film has run out, as on the console");
    return changed;
}

bool RendererRow() {
#ifdef _WIN32
    static const app::Renderer kRenderers[] = {app::Renderer::D3D12, app::Renderer::Vulkan, app::Renderer::D3D11};
    static const char* const kNames[] = {"Direct3D 12", "Vulkan", "Direct3D 11"};
    app::Settings& s = app::Get();
    static const app::Renderer at_start = s.renderer;
    int at = 0;
    for (int i = 0; i < 3; i++)
        if (kRenderers[i] == s.renderer) at = i;
    // Direct3D 11 is left out where the game's own effects need Direct3D 12
    static const int count = gpu::Renderer(app::Renderer::D3D11) == app::Renderer::D3D11 ? 3 : 2;
    const bool changed = ImGui::Combo("Renderer", &at, kNames, count);
    if (changed) s.renderer = kRenderers[at];
    if (s.renderer != at_start) ImGui::TextDisabled("The renderer changes the next time the game starts");
    return changed;
#else
    return false;
#endif
}

void Defaults() {
    g_hold_to_skip = true;
    g_fast_loading = true;
    g_invert_x = g_invert_y = false;
    g_speed_x = g_speed_y = 100;
    g_fov = 100;
    g_hud_place = 0;
    g_hud_size = 100;
}

void PanelPad(const input::Pad& pad) {
    enum { kB = 1, kBlack = 4, kWhite = 5, kDown = 0x40 };  // input::Pad::analog: the bumpers are Black and White
    static bool b_was = true, left_was = true, right_was = true;
    const bool b = pad.analog[kB] > kDown, left = pad.analog[kWhite] > kDown, right = pad.analog[kBlack] > kDown;
    if (b && !b_was) g_back = true;
    if (left && !left_was) g_turn--;
    if (right && !right_was) g_turn++;
    b_was = b, left_was = left, right_was = right;
}

bool PanelClosed() {
    // B also closes an open list, which ImGui may have done by now: only a list gone for a few frames counts as none
    static int since = 0;
    since = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ? 0 : std::min(since + 1, 100);
    const bool pressed = g_back.exchange(false);
    return pressed && since > 8;
}

uint32_t PanelTabs(const char* const* names, uint32_t count, float width) {
    if (const int turn = g_turn.exchange(0)) {
        g_page = uint32_t((int(g_page) + turn % int(count) + int(count)) % int(count));
        ImGui::SetKeyboardFocusHere();  // the tabs take no focus: the first row of the page
    }
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const ImVec2 size((width - gap * float(count - 1)) / float(count), 0);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);  // the bumpers turn the page
    for (uint32_t i = 0; i < count; i++) {
        const bool now = i == g_page;
        if (i) ImGui::SameLine();
        if (now) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        if (ImGui::Button(names[i], size)) g_page = i;
        if (now) ImGui::PopStyleColor();
    }
    ImGui::PopItemFlag();
    ImGui::Spacing();
    return g_page;
}

void ScriptPad(int port, input::Pad& pad) {
    static const char* spec = std::getenv("XBE_PAD");
    if (!spec || port != 0) return;
    struct Press {
        float at, held;
        int what;
        bool done;
    };
    static const char* const kNames[] = {"up", "down", "left", "right", "start", "back", "l3", "r3", "a", "b", "x", "y", "rb", "lb",
                                         "lt", "rt", "lup", "ldown", "lright", "lleft", "rup", "rdown", "rright", "rleft", "shot", "capture"};
    static std::vector<Press> presses = [] {
        std::vector<Press> v;
        for (const char* p = spec; *p;) {
            char* e;
            const float at = std::strtof(p, &e);
            if (*e != ':') break;
            const char* name = e + 1;
            const size_t len = std::strcspn(name, " :");
            const float held = name[len] == ':' ? std::strtof(name + len + 1, nullptr) : 0.15f;
            for (int i = 0; i < int(std::size(kNames)); i++)
                if (std::strlen(kNames[i]) == len && !std::strncmp(kNames[i], name, len)) v.push_back({at, held, i, false});
            p = name + std::strcspn(name, " ");
            while (*p == ' ') p++;
        }
        return v;
    }();
    using clock = std::chrono::steady_clock;
    static const clock::time_point first = clock::now();
    const float t = std::chrono::duration<float>(clock::now() - first).count();
    pad.connected = true;
    for (Press& p : presses) {
        if (t < p.at) continue;
        if (p.what >= 24) {
            if (!p.done) (p.what == 24 ? gpu::g_window_shot : gpu::g_capture) = true;
            p.done = true;
        } else if (t < p.at + p.held) {
            if (p.what < 8) pad.buttons |= uint16_t(1u << p.what);
            else if (p.what < 16) pad.analog[p.what - 8] = 255;
            else {
                int16_t& axis = p.what < 18 ? pad.ly : p.what < 20 ? pad.lx : p.what < 22 ? pad.ry : pad.rx;
                axis = p.what & 1 ? -32767 : 32767;
            }
        }
    }
}

}  // namespace extras
