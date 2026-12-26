// The recomp settings panel: F1, or BACK + START on a controller. Every change applies and saves at once.
#include "menu.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include <imgui.h>

#include "app/app.h"
#include "audio/audio.h"
#include "bloom.h"
#include "gpu/backend.h"
#include "mods.h"
#include "smaa.h"
#include "watchdog.h"
#include "wide.h"
#include "xdk/d3d8.h"
#include "kernel/kernel.h"
#include "xdk/d3d8.h"

namespace menu {

namespace {

std::atomic<bool> g_open{false};
std::atomic<bool> g_ask_exit{false};

// The game's own widescreen switch: set, its projection widens the view and its 2D layout keeps its shape
// (read by sub_000C3310, sub_0045BC70 and others). Nothing in the game sets it on this console build.
constexpr uint32_t kGameWidescreen = 0x945678;

// the title screen's dark stone and red seal
constexpr ImVec4 kPanelBg{0.03f, 0.03f, 0.035f, 0.95f};
constexpr ImVec4 kBorder{0.55f, 0.10f, 0.10f, 0.90f};
constexpr ImVec4 kText{0.90f, 0.89f, 0.87f, 1.0f};
constexpr ImVec4 kDim{0.60f, 0.58f, 0.56f, 1.0f};
constexpr ImVec4 kHeading{0.85f, 0.25f, 0.22f, 1.0f};
constexpr ImVec4 kFrame{0.12f, 0.11f, 0.12f, 1.0f};
constexpr ImVec4 kFrameHot{0.30f, 0.08f, 0.08f, 1.0f};
constexpr ImVec4 kFrameActive{0.45f, 0.10f, 0.10f, 1.0f};
constexpr std::pair<ImGuiCol, ImVec4> kColors[] = {
    {ImGuiCol_WindowBg, kPanelBg},         {ImGuiCol_PopupBg, kPanelBg},          {ImGuiCol_Border, kBorder},
    {ImGuiCol_Text, kText},                {ImGuiCol_FrameBg, kFrame},            {ImGuiCol_FrameBgHovered, kFrameHot},
    {ImGuiCol_FrameBgActive, kFrameActive}, {ImGuiCol_Button, kFrame},             {ImGuiCol_ButtonHovered, kFrameHot},
    {ImGuiCol_ButtonActive, kFrameActive},  {ImGuiCol_Header, kFrameHot},          {ImGuiCol_HeaderHovered, kFrameHot},
    {ImGuiCol_HeaderActive, kFrameActive},  {ImGuiCol_CheckMark, kHeading},        {ImGuiCol_SliderGrab, kHeading},
    {ImGuiCol_SliderGrabActive, kHeading},  {ImGuiCol_Separator, kBorder},         {ImGuiCol_NavHighlight, kHeading},
};

// every size the monitor offers, smallest first
std::vector<app::Mode> Modes() {
    std::vector<app::Mode> modes;
    for (const app::Mode& m : app::DisplayModes()) {
        if (m.width < 640 || m.height < 480) continue;
        bool seen = std::any_of(modes.begin(), modes.end(),
                                [&](const app::Mode& o) { return o.width == m.width && o.height == m.height; });
        if (!seen) modes.push_back(m);
    }
    std::sort(modes.begin(), modes.end(), [](const app::Mode& a, const app::Mode& b) {
        return a.width != b.width ? a.width < b.width : a.height < b.height;
    });
    return modes;
}

std::string ModeName(uint32_t w, uint32_t h) {
    if (!w || !h) {
        app::Mode d = app::Desktop();
        return "Desktop (" + std::to_string(d.width) + " x " + std::to_string(d.height) + ")";
    }
    return std::to_string(w) + " x " + std::to_string(h);
}

void Heading(const char* text) {
    ImGui::Spacing();
    ImGui::TextColored(kHeading, "%s", text);
    ImGui::Separator();
}

// a combo over fixed names; true when the choice changed
bool Choice(const char* label, uint32_t& index, const char* const* names, uint32_t count) {
    bool changed = false;
    if (ImGui::BeginCombo(label, names[std::min(index, count - 1)])) {
        for (uint32_t i = 0; i < count; i++) {
            if (ImGui::Selectable(names[i], i == index) && i != index) {
                index = i;
                changed = true;
            }
            if (i == index) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool DrawDisplay(app::Settings& s) {
    bool changed = false;
    Heading("Display");
    static const char* const kModeNames[] = {"Fullscreen", "Borderless window", "Window"};
    uint32_t mode = uint32_t(s.display_mode);
    if (Choice("Display mode", mode, kModeNames, 3)) {
        s.display_mode = app::DisplayMode(mode);
        changed = true;
    }
    static const std::vector<app::Mode> modes = Modes();
    if (ImGui::BeginCombo("Resolution", ModeName(s.width, s.height).c_str())) {
        if (ImGui::Selectable(ModeName(0, 0).c_str(), !s.width) && s.width) {
            s.width = s.height = 0;
            changed = true;
        }
        for (const app::Mode& m : modes) {
            bool current = m.width == s.width && m.height == s.height;
            if (ImGui::Selectable(ModeName(m.width, m.height).c_str(), current) && !current) {
                s.width = m.width;
                s.height = m.height;
                changed = true;
            }
            if (current) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    static const char* const kAspectNames[] = {"Auto (fills the screen)", "Off (4:3)", "16:9"};
    changed |= Choice("Widescreen", s.aspect, kAspectNames, 3);
    return changed;
}

// HDR output, the brightness of the game's white and of its highlights
[[maybe_unused]] bool DrawHdr(app::Settings& s) {
    bool changed = false;
    Heading("HDR");
    app::Hdr state = app::HdrState();
    bool usable = state != app::Hdr::NoRenderer;
    ImGui::BeginDisabled(!usable);
    changed |= ImGui::Checkbox("HDR", &s.hdr);
    ImGui::EndDisabled();
    if (!usable) {
        ImGui::TextColored(kDim, "HDR needs the Direct3D 12 renderer");
    } else if (state == app::Hdr::DisplayOff) {
        ImGui::TextColored(kDim, s.hdr ? "Waiting for Windows HDR: turn on HDR for this display in Windows"
                                       : "Windows HDR is off for this display");
    } else if (state == app::Hdr::On) {
        ImGui::TextColored(kDim, "HDR is on");
    }
    ImGui::BeginDisabled(!usable || !s.hdr);
    int paper = int(s.hdr_paper), peak = int(s.hdr_peak);
    if (ImGui::SliderInt("Paper white", &paper, int(app::kHdrPaperMin), int(app::kHdrPaperMax), "%d nits")) {
        s.hdr_paper = uint32_t(std::clamp(paper / 10 * 10, int(app::kHdrPaperMin), int(app::kHdrPaperMax)));
        changed = true;
    }
    if (ImGui::SliderInt("Peak brightness", &peak, int(app::kHdrPeakMin), int(app::kHdrPeakMax), "%d nits")) {
        s.hdr_peak = uint32_t(std::clamp(peak / 50 * 50, int(app::kHdrPeakMin), int(app::kHdrPeakMax)));
        changed = true;
    }
    ImGui::EndDisabled();
    if (uint32_t display = app::HdrDisplayPeak(); usable && display)
        ImGui::TextColored(kDim, "This display reports a peak of %u nits", display);
    return changed;
}

bool DrawGraphics(app::Settings& s) {
    bool changed = false;
    Heading("Graphics");
    changed |= extras::RendererRow();
    int percent = int(s.render_percent);
    if (ImGui::SliderInt("Render scale", &percent, 50, 200, "%d%%")) {
        s.render_percent = uint32_t(std::clamp(percent / 25 * 25, 50, 200));
        changed = true;
    }
    changed |= ImGui::Checkbox("Vertical sync", &s.vsync);
    // a cap from the settings file that is not listed keeps its place in the list
    static const uint32_t kCaps[] = {30, 60, 90, 120, 144, 165, 240, app::kFpsCapRefresh, 0};
    constexpr uint32_t kCapCount = uint32_t(std::size(kCaps));
    auto cap_name = [](uint32_t cap) {
        if (cap == app::kFpsCapRefresh) return std::string("Monitor refresh rate");
        return cap ? std::to_string(cap) + " fps" : std::string("Unlimited");
    };
    if (ImGui::BeginCombo("Frame rate cap", cap_name(s.fps_cap).c_str())) {
        for (uint32_t i = 0; i < kCapCount; i++) {
            bool current = kCaps[i] == s.fps_cap;
            if (ImGui::Selectable(cap_name(kCaps[i]).c_str(), current) && !current) {
                s.fps_cap = kCaps[i];
                changed = true;
            }
            if (current) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    if (uint32_t game = app::GameRate(); game && (!s.fps_cap || s.fps_cap > game || s.fps_cap == app::kFpsCapRefresh))
        ImGui::TextColored(kDim, "The game runs at %u fps: its speed is tied to it", game);
    static const char* const kAnisoNames[] = {"As the game asks", "2x", "4x", "8x", "16x"};
    static const uint32_t kAniso[] = {0, 2, 4, 8, 16};
    uint32_t aniso = 0;
    for (uint32_t i = 0; i < 5; i++)
        if (kAniso[i] == s.aniso) aniso = i;
    if (Choice("Anisotropic filtering", aniso, kAnisoNames, 5)) {
        s.aniso = kAniso[aniso];
        changed = true;
    }
    return changed;
}

// Every setting as a first run has it. The co-op address is no preference, and stays; so does the language, which
// only changes at the next start.
void Defaults() {
    app::Settings& s = app::Get();
    std::string join_ip = std::move(s.join_ip);
    uint32_t language = s.language;
    s = app::Settings{};
    s.join_ip = std::move(join_ip);
    s.language = language;
    bloom::g_level = 2;
    bloom::g_soft_focus = false;
    bloom::g_hud_opacity = 100;
    smaa::g_mode = 0;
    d3d::g_title_ramp = true;
    audio::SetOutputMode(s.audio_output);
    Opt() = Options{};
    extras::Defaults();
    mods::g_enabled = mods::kOnAtFirst;
    app::Save();
    app::ApplyDisplay();
}

bool DrawEffects() {
    bool other = false;
    static const char* const kBloomNames[] = {"Off", "Original", "High", "Very High"};
    if (bloom::g_level > 3) bloom::g_level = 2;
    other |= Choice("Bloom", bloom::g_level, kBloomNames, 4);
    ImGui::TextColored(kDim, "The glow around fire and bright things: at the console's resolution,");
    ImGui::TextColored(kDim, "or at twice (High) and four times (Very High) that");
    other |= ImGui::Checkbox("Soft focus", &bloom::g_soft_focus);
    ImGui::TextColored(kDim, "A blurred copy of the picture laid over it, for a hazy look. Off: sharp");
#ifdef _WIN32
    static const bool d3d12 = gpu::Renderer(app::Get().renderer) == app::Renderer::D3D12;  // as the game started
    ImGui::BeginDisabled(!d3d12);
    static const char* const kAaNames[] = {"Off", "SMAA"};
    if (smaa::g_mode > 1) smaa::g_mode = 1;
    other |= Choice("Anti-aliasing", smaa::g_mode, kAaNames, 2);
    ImGui::TextColored(kDim, "SMAA smooths jagged edges over the finished picture, at very little cost");
    if (!d3d12) ImGui::TextColored(kDim, "It needs the Direct3D 12 renderer");
    ImGui::EndDisabled();
#endif
    other |= ImGui::Checkbox("Console contrast", &d3d::g_title_ramp);
    ImGui::TextColored(kDim, "On: shadows darkened as the console showed them, which can hide dark things");
    ImGui::TextColored(kDim, "Off: the picture as the game drew it");
    return other;
}

bool DrawView() {
    Heading("Camera");
    bool other = extras::CameraRows();
    Heading("HUD");
    other |= extras::HudRows();
    // in steps of 5%, so that keys and a controller cross it quickly
    int hud = int(std::min(bloom::g_hud_opacity, 100u)) / 5;
    const std::string hud_text = std::to_string(hud * 5) + "%%";
    if (ImGui::SliderInt("HUD opacity", &hud, 0, 20, hud_text.c_str(), ImGuiSliderFlags_NoInput)) {
        bloom::g_hud_opacity = uint32_t(std::clamp(hud, 0, 20) * 5);
        other = true;
    }
    ImGui::TextColored(kDim, "The health and sand medallion. Hints and subtitles stay");
    return other;
}

bool DrawGame(app::Settings& s) {
    Heading("Game");
    bool other = extras::FilmRows();
    // The first six in the game's own order: see sub_00031510 in src/game/hooks.cpp. The rest are placeholders for
    // languages the game was not made in, where it plays in English. The panel's font has Latin letters only.
    static const char* const kLanguageNames[] = {
        "English", "Fran\xC3\xA7" "ais", "Espa\xC3\xB1ol", "Italiano", "Deutsch", "Nederlands",
        "Portugu\xC3\xAAs (n/a)", "Russian (n/a)", "Chinese (n/a)",
        "Japanese (n/a)", "Korean (n/a)"};
    constexpr uint32_t kLanguageCount = sizeof(kLanguageNames) / sizeof(kLanguageNames[0]);
    if (s.language >= kLanguageCount) s.language = 0;
    other |= Choice("Language", s.language, kLanguageNames, kLanguageCount);
    if (s.language > 5) ImGui::TextColored(kDim, "Not in the game, which plays in English");
    ImGui::TextColored(kDim, "Read when the game starts: restart to change");
    other |= ImGui::Checkbox("Skip intro videos", &Opt().skip_intros);
    other |= ImGui::Checkbox("Skip the opening cinematic", &Opt().skip_opening);
    return other;
}

void DrawPanel(double fps) {
    ImGuiIO& io = ImGui::GetIO();
    float em = std::max(16.0f, io.DisplaySize.y / 36.0f);
    float scale = em / ImGui::GetFontSize();
    for (const auto& [slot, colour] : kColors) ImGui::PushStyleColor(slot, colour);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em, em * 0.8f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(em * 0.4f, em * 0.25f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em * 0.5f, em * 0.4f));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x / 2, io.DisplaySize.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(io.DisplaySize.x * 0.92f, em * 36), 0));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoCollapse;
    static bool was_open = false;
    if (!was_open) ImGui::SetNextWindowFocus();
    was_open = true;
    if (ImGui::Begin("##recomp", nullptr, kFlags)) {
        ImGui::SetWindowFontScale(scale);
        ImGui::TextColored(kHeading, "RECOMP SETTINGS");
        ImGui::SameLine();
        ImGui::TextColored(kDim, "  %.0f fps", fps);
        ImGui::PushItemWidth(em * 16);
        ImGui::PushTextWrapPos(0);  // the notes under a setting stay inside the panel
        app::Settings& s = app::Get();
        bool display = false, other = false;
        static const char* const kTabs[] = {"Picture", "Graphics", "Camera, HUD", "Game", "Mods"};
        switch (extras::PanelTabs(kTabs, 5, ImGui::GetContentRegionAvail().x)) {
            case 0:
                display = DrawDisplay(s);
                // HDR output and the anti-aliasing pass are the Direct3D 12 renderer's: Linux, drawn by Vulkan, leaves
                // them out
#ifdef _WIN32
                other |= DrawHdr(s);
#endif
                break;
            case 1:
                other |= DrawGraphics(s);
                other |= DrawEffects();
                break;
            case 2:
                other |= DrawView();
                break;
            case 4:
                other |= mods::Page(ImGui::GetContentRegionAvail().x);
                break;
            default:
                other |= DrawGame(s);
        }
        ImGui::PopTextWrapPos();
        ImGui::PopItemWidth();
        if (extras::PanelClosed()) g_open = false;
        if (display || other) app::Save();
        if (display) app::ApplyDisplay();
        ImGui::Spacing();
        ImGui::Separator();
        if (ImGui::Button("Close")) g_open = false;
        ImGui::SameLine();
        if (ImGui::Button("Default")) Defaults();
        ImGui::SameLine();
        ImGui::TextColored(kDim, "LB / RB: page   B: close   Applied at once");
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(int(std::size(kColors)));
    if (!g_open) was_open = false;
}

void Line(const char* text, float size, ImVec2 at, float alpha) {
    ImFont* font = ImGui::GetFont();
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddText(font, size, ImVec2(at.x + 1, at.y + 1), ImGui::GetColorU32(ImVec4(0, 0, 0, alpha)), text);
    dl->AddText(font, size, at, ImGui::GetColorU32(ImVec4(kText.x, kText.y, kText.z, alpha)), text);
}

// a line at the bottom for the first seconds, so the panel can be found
void DrawHint() {
    using clock = std::chrono::steady_clock;
    static const clock::time_point start = clock::now();
    float t = std::chrono::duration<float>(clock::now() - start).count();
    constexpr float kShown = 12.0f, kFade = 2.0f;
    if (t > kShown) return;
    float alpha = std::min(1.0f, (kShown - t) / kFade);
    ImGuiIO& io = ImGui::GetIO();
    float size = std::max(15.0f, io.DisplaySize.y / 40.0f);
    const char* text = "F1 or BACK + START: recomp settings";
    ImVec2 extent = ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0, text);
    Line(text, size, ImVec2(io.DisplaySize.x - extent.x - size, io.DisplaySize.y - extent.y - size * 0.8f), alpha);
}

// asked before the game closes: the controller answers in keyboard::Pad, the mouse here
void DrawExitQuestion() {
    ImGuiIO& io = ImGui::GetIO();
    float em = std::max(16.0f, io.DisplaySize.y / 36.0f);
    for (const auto& [slot, colour] : kColors) ImGui::PushStyleColor(slot, colour);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em, em * 0.8f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(em * 0.6f, em * 0.25f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em * 0.5f, em * 0.5f));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x / 2, io.DisplaySize.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize;
    float scale = em / ImGui::GetFontSize();
    if (ImGui::Begin("##exit", nullptr, kFlags)) {
        ImGui::SetWindowFontScale(scale);
        ImGui::TextColored(kHeading, "EXIT GAME");
        ImGui::Separator();
        ImGui::TextUnformatted("Close the game and return to Windows?");
        ImGui::TextColored(kDim, "Progress since the last save is lost.");
        ImGui::Spacing();
        if (ImGui::Button("Exit")) app::Quit();
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) g_ask_exit = false;
        ImGui::SameLine();
        ImGui::TextColored(kDim, "  A: exit   B: cancel");
    }
    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(int(std::size(kColors)));
}

}  // namespace

Options& Opt() {
    static Options o;
    return o;
}

bool Open() { return g_open; }
void Toggle() { g_open = !g_open; }
void AskExit(bool ask) { g_ask_exit = ask; }
bool AskingExit() { return g_ask_exit; }

void Draw(double fps) {
    watchdog::Frame();
    // each frame: the setting can change mid game
    bool wide = app::Widescreen();
    *static_cast<uint8_t*>(kernel::HostPtr(kGameWidescreen)) = wide ? 1 : 0;
    // the game leaves most of its 2D (logo, menus, HUD) at 4:3 coordinates: keep their shape on the wider frame
    extras::WideFrame(app::Get().aspect == 0);
    d3d::State().squeeze_x = 1 / extras::Wider();
    extras::DrawPrompt();
    ImGui::GetIO().MouseDrawCursor = g_open || g_ask_exit;
    if (g_ask_exit) DrawExitQuestion();
    else if (g_open) DrawPanel(fps);
    else DrawHint();
}

}  // namespace menu
