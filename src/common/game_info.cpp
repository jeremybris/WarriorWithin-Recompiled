#include <string>

#include <toml++/toml.hpp>

#include "app/app.h"
#include "bloom.h"
#include "smaa.h"
#include "xdk/d3d8.h"
#include "keyboard.h"
#include "menu.h"
#include "mods.h"
#include "watchdog.h"
#include "wide.h"

// what the runtime asks of the game; strings must be set, hooks may stay null
// The game's gamma ramp (console contrast) is on unless the settings turn it off: it pushes dark tones down, level 16
// to 7, as the console did; a monitor can show those as black. Set before the settings load.
static const bool kRampDefault = (d3d::g_title_ramp = true);

static void Init() {
    watchdog::Init();
    bloom::Init();
    mods::Init();
}

constinit const char* const mods::kOnAtFirst = "Warrior Within Essential Fixes.jtmod";

// [mods] enabled in the settings file
static void LoadMods(const void* table) {
    mods::g_enabled = (*static_cast<const toml::table*>(table))["mods"]["enabled"].value_or(std::string(mods::kOnAtFirst));
}
static void SaveMods(void* table) {
    static_cast<toml::table*>(table)->insert_or_assign("mods", toml::table{{"enabled", mods::g_enabled}});
}

// the mods that change what weapons take: the same change is in src/game/hooks.cpp
bool g_weapons_last = false;
const mods::Game mods::kGame = {
    .name = "WW",
    .archive = "prince.bf",
    .natives = {{0x3207CBB5, 0x5969AEE1845BA544, &g_weapons_last},   // unbreakable_weapons_WW
                {0x3D000020, 0xD72CF9F5FB086336, &g_weapons_last}},
    .collections = {"Warrior Within Essential Fixes"},
};

const app::GameInfo app::kGame = {
    .title = L"Prince of Persia: Warrior Within",              // window and splash
    .short_title = L"Warrior Within",              // message boxes
    .name = L"PoPWW",                     // window classes, crash dumps, handover event
    .log = "popww",                       // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "PoPWW"}}, // each recompiled xbe and its exe, for title launches
    .options = {{"hold_to_skip", &extras::g_hold_to_skip, nullptr},
                {"fast_loading", &extras::g_fast_loading, nullptr},
                {"field_of_view", nullptr, &extras::g_fov},
                {"camera_speed_x", nullptr, &extras::g_speed_x},
                {"camera_speed_y", nullptr, &extras::g_speed_y},
                {"camera_invert_x", &extras::g_invert_x, nullptr},
                {"camera_invert_y", &extras::g_invert_y, nullptr},
                {"hud_layout", nullptr, &extras::g_hud_place},
                {"hud_size", nullptr, &extras::g_hud_size},
                {"skip_intros", &menu::Opt().skip_intros, nullptr},
                {"skip_opening_cinematic", &menu::Opt().skip_opening, nullptr},
                {"bloom", nullptr, &bloom::g_level},
                {"soft_focus", &bloom::g_soft_focus, nullptr},
                {"hud_opacity", nullptr, &bloom::g_hud_opacity},
                {"anti_aliasing", nullptr, &smaa::g_mode},
                {"console_contrast", &d3d::g_title_ramp, nullptr}},  // game settings kept in the settings file
    .load = LoadMods,                     // reads more from the settings file's toml::table
    .save = SaveMods,                     // writes more into it
    .init = Init,                          // after the settings load, before the window and boot
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = nullptr,                    // the game window is up
    .message = keyboard::Message,               // window messages first; true takes one
    .ui = menu::Draw,                     // ImGui drawing each frame
    .pad = keyboard::Pad,                   // changes a polled pad
    .rumble = nullptr,                    // changes a rumble before it is set
};
