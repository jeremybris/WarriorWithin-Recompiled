// Mods in the PoP Mod Manager's format (.jtmod files in the mods folder), for the recomp menu's Mods page. The same file
// in the ports of Warrior Within and The Two Thrones.
//
// A mod replaces records of entries of the game's archive. The game's file is never written: the entries the chosen
// mods change are rebuilt in memory as the game starts and read in place of the archive's (kernel::FileOverlay).
//
// Mods are made from the PC version. The Xbox version's objects are the same, but its models, pictures and movements are
// in another format, and its scripts are built into the program: a mod that changes those can't be used, unless the port
// has the same change of its own (Native).
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mods {
// a script a mod replaces that the port has the same change for: its key, and a hash of the mod's version of it
struct Native {
    uint32_t key;
    uint64_t hash;
    bool* effect;  // set as the game starts with such a mod on
};
struct Game {
    const char* name;     // the game's in mod files
    const char* archive;  // its file, in lower case
    std::vector<Native> natives;
    std::vector<const char*> collections;  // names of mods made of separate fixes, which may be used in part
};
extern const Game kGame;  // game_info.cpp
extern const char* const kOnAtFirst;  // game_info.cpp: what [mods] enabled is on a new install

struct Row {
    std::string file, name, author, version, about;
    std::string problem;   // why it can't be used, or isn't; empty: nothing wrong
    std::string note;      // what else there is to know
    bool usable = true;    // false: it can't be turned on
    bool on = false;       // chosen, for the next start
    bool running = false;  // the game runs with it now
};

extern std::string g_enabled;  // [mods] enabled: the chosen mods' file names, "|" between them

void Init();                                 // before the game boots
std::vector<Row> Rows();                     // any thread, cheap enough for each frame
void Set(const std::string& file, bool on);  // for the next start
std::filesystem::path Folder();              // made when it isn't there
bool Page(float width);                      // the menu's page (mods_page.cpp); true when a choice changed
}  // namespace mods
