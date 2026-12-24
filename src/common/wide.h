// The wide picture and the settings shared by the ports of Warrior Within and The Two Thrones (the same file in both).
//
// The game has a 16:9 mode of its own: it multiplies the camera's angle by 4/3. That fits 16:9 alone, and as the angle
// is multiplied, not its tangent, the picture also takes in more above and below (8% at the usual angle, 30% at a wide
// one), so the prince is drawn smaller than at 4:3. Here the view is widened as in the port of The Sands of Time: the
// height stays what it is at 4:3 and the sides gain what the picture's shape has room for, whatever that shape.
#pragma once
#include <cstdint>

#include "core/input.h"
#include "cpu/x86_context.h"
#include "extras.h"

namespace extras {

struct WideGame {
    uint32_t flag;         // the game's own 16:9 switch, a byte
    uint32_t shapes;       // its table of picture shapes, 1 to 7, a float each
    uint32_t hud_angle;    // the share of the camera's angle the HUD's scale is worked out from at 16:9 (2/3)
    uint32_t hud_scale;    // and the width it is worked out for (426.667)
};
extern const WideGame kWide;

constexpr float kWidest = 32.0f / 9.0f;

// Once a frame, before the picture is shown: the shape it has. `fill`: the screen's own shape, else 16:9
void WideFrame(bool fill);
// the game's functions that set a camera's projection (the camera at [esp+4]) and its culling planes (in esi)
void Project(X86Context& ctx, uint8_t* base, X86Func* original);
void Planes(X86Context& ctx, uint8_t* base, X86Func* original);

// ---- rows of the settings panel; true when a setting changed
bool CameraRows();
bool HudRows();
bool FilmRows();
extern bool g_fast_loading;  // a loading screen ends when the level is loaded, not when its films have run out
// The game waits here for its loading screen to close, the level loaded: the thread that plays the "LoadIn" film runs it
// to its end, then all of "LoadOut".
void LoadingDone(X86Context& ctx, uint8_t* base, X86Func* original);
bool RendererRow();   // Windows: which graphics interface draws
void Defaults();      // the settings above as a first run has them (not the renderer's)

// The panel by controller: while it is open the port hands the controller here, before the game's is emptied.
void PanelPad(const input::Pad& pad);
bool PanelClosed();                                     // B was pressed with no list open: once
uint32_t PanelTabs(const char* const* names, uint32_t count, float width);  // LB and RB, or a click; the page shown


// A test aid: XBE_PAD="3:start 9:a:1.4 12:lup:2 15:shot" presses at those seconds, each for 0.15 s or as long as it
// says; "shot" saves the window's picture and "capture" a frame's steps to XBE_CAPTURE_DIR.
void ScriptPad(int port, input::Pad& pad);

}  // namespace extras
