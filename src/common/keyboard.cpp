// Keyboard as the controller on port 1, merged with a real controller when one is plugged in.
// Key state comes from the game window's own messages, so nothing is read while another window has the focus.
#include "keyboard.h"

#include "game_menu.h"
#include "menu.h"
#include "wide.h"
#include "app/app.h"

#include <windows.h>

#include <algorithm>
#include <atomic>

namespace keyboard {

namespace {

std::atomic<bool> g_keys[256];

bool Down(int vk) { return g_keys[vk & 0xFF].load(std::memory_order_relaxed); }

// Pad::buttons bits
enum : uint16_t { kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kStart = 16, kBack = 32, kLeftThumb = 64, kRightThumb = 128 };
// Pad::analog slots
enum { kA, kB, kX, kY, kBlack, kWhite, kLeftTrigger, kRightTrigger };

struct ButtonKey {
    int vk;
    uint16_t button;
};
struct AnalogKey {
    int vk;
    int slot;
};

// The bindings. Movement is WASD (left stick), the camera is on the arrow keys (right stick).
constexpr ButtonKey kButtonKeys[] = {
    {VK_RETURN, kStart}, {VK_ESCAPE, kStart}, {VK_BACK, kBack}, {VK_TAB, kBack},
    {'T', kUp},          {'G', kDown},        {'F', kLeft},     {'H', kRight},
    {'C', kLeftThumb},   {'V', kRightThumb},
};
constexpr AnalogKey kAnalogKeys[] = {
    {VK_SPACE, kA},            // jump, roll, confirm
    {'L', kB},                 // action, cancel
    {'J', kX},                 // primary weapon
    {'K', kY},                 // secondary weapon, pick up
    {'E', kBlack},
    {'R', kWhite},
    {'Q', kLeftTrigger},       // sand powers
    {VK_SHIFT, kRightTrigger}, // block, wall run
};

int16_t Axis(int negative, int positive, bool slow) {
    int v = (Down(positive) ? 1 : 0) - (Down(negative) ? 1 : 0);
    return int16_t(v * (slow ? 14000 : 32767));
}

}  // namespace

bool Message(void*, uint32_t msg, uintptr_t wp, intptr_t lp, intptr_t*) {
    switch (msg) {
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (wp == VK_F1 && !(lp & (intptr_t(1) << 30))) menu::Toggle();  // not on auto-repeat
            g_keys[wp & 0xFF] = true;
            break;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            g_keys[wp & 0xFF] = false;
            break;
        case WM_KILLFOCUS:
            for (auto& k : g_keys) k = false;
            break;
    }
    return false;  // the window still handles its own keys
}

void Pad(int port, input::Pad& p) {
    if (port != 0) return;
    p.connected = true;
    for (const ButtonKey& k : kButtonKeys)
        if (Down(k.vk)) p.buttons |= k.button;
    for (const AnalogKey& k : kAnalogKeys)
        if (Down(k.vk)) p.analog[k.slot] = 0xFF;
    extras::ScriptPad(port, p);
    // a stick the keys push wins over the controller's; Ctrl walks
    bool slow = Down(VK_CONTROL);
    int16_t lx = Axis('A', 'D', slow), ly = Axis('S', 'W', slow);
    int16_t rx = Axis(VK_LEFT, VK_RIGHT, false), ry = Axis(VK_DOWN, VK_UP, false);
    if (lx && ly) {  // diagonals stay on the stick's circle
        lx = int16_t(lx * 0.7071f);
        ly = int16_t(ly * 0.7071f);
    }
    if (lx || ly) p.lx = lx, p.ly = ly;
    if (rx || ry) p.rx = rx, p.ry = ry;
    // BACK + START together opens the settings panel, and so does A on the game's own Options > Recomp entry
    static bool chord = false, a_down = false, settle = false;
    bool both = (p.buttons & (kBack | kStart)) == (kBack | kStart) && !Down(VK_RETURN) && !Down(VK_ESCAPE);
    if (both && !chord) menu::Toggle();
    chord = both;
    // A on the game's own Exit Game entry asks first; then A leaves and B stays
    static bool b_down = false;
    bool a = p.analog[kA] > 0x40, b = p.analog[kB] > 0x40;
    game_menu::Entry focus = menu::Open() ? game_menu::Entry::None : game_menu::Focused();
    bool entry = focus != game_menu::Entry::None;
    if (menu::AskingExit()) {
        if (a && !a_down) app::Quit();
        if (b && !b_down) menu::AskExit(false);
    } else if (entry && a && !a_down) {
        if (focus == game_menu::Entry::Recomp) menu::Toggle();
        else menu::AskExit(true);
    }
    a_down = a;
    b_down = b;
    if (entry) p.analog[kA] = 0;  // the game has nothing behind that button
    if (menu::Open()) extras::PanelPad(p);
    extras::Pad(port, p);
    // while the panel is up the game sees an idle controller, and after it until everything is let go: the press
    // that closed the panel is not one for the game
    bool held = p.buttons != 0;
    for (uint8_t v : p.analog) held |= v > 0x40;
    if (menu::Open() || menu::AskingExit() || both) settle = true;
    else if (!held) settle = false;
    if (settle) {
        p = {};
        p.connected = true;
    }
}

}  // namespace keyboard
