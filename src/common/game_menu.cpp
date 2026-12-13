#include "game_menu.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "kernel/kernel.h"

namespace game_menu {

namespace {

namespace fs = std::filesystem;

constexpr const char* kLanguages[] = {"ENGLISH", "FRENCH", "GERMAN", "SPANISH", "ITALIAN", "DUTCH"};

// A button added to one of the game's pages: a copy of one the page has, under a new name. Its caption is its label
// as written (a label without '#' is not looked up in the game's texts). Positions are the caption's top left on the
// 640x480 page.
struct Addition {
    Entry entry;
    const char* package;   // the file in D:\Menu\<language>
    const char* page;
    const char* name;      // the widget's name
    const char* label;
    const char* copy_of;
    const char* position;
    const char* up;        // its neighbours, "NULL" for none
    const char* down;
    const char* left;
    const char* right;
    const char* above[3];  // the buttons whose DOWN leads to it; for Recomp, whose UP does
    bool reached_up;
};
constexpr Addition kAdditions[] = {
    // in the middle of the medallion, which the four original entries ring
    {Entry::Recomp, "P5COMMON.MGM", "P_Options", "Recomp", "Recomp", "Controls", "268 250", "NULL", "Display",
     "Sounds", "Controls", {"Sounds", "Display", nullptr}, true},
    // under the two rows of the main menu and of the pause menu
    {Entry::Exit, "P5MAIN.MGM", "P_MainMenu", "ExitGame", "Exit Game", "Options", "282 434", "ExtraFeatures", "NULL",
     "Options", "XboxLive", {"Options", "ExtraFeatures", "XboxLive"}, false},
    {Entry::Exit, "P5INGAME.MGM", "P_InGameMenu", "ExitGame", "Exit Game", "Quit", "282 434", "Quit", "NULL",
     "Combo List", "XboxLive", {"Combo List", "Quit", "XboxLive"}, false},
};

// [begin, end) of the first <tag>...</tag> at or after `from`, both tags included
bool Element(const std::string& s, const std::string& tag, size_t from, size_t limit, size_t& begin, size_t& end) {
    std::string open = "<" + tag + ">", close = "</" + tag + ">";
    begin = s.find(open, from);
    if (begin == std::string::npos || begin >= limit) return false;
    end = s.find(close, begin);
    if (end == std::string::npos || end >= limit) return false;
    end += close.size();
    return true;
}

// the <BUTTONINST> named `name` inside [from, limit)
bool Button(const std::string& s, const std::string& name, size_t from, size_t limit, size_t& begin, size_t& end) {
    size_t at = s.find("<NAME>" + name + "</NAME>", from);
    if (at == std::string::npos || at >= limit) return false;
    begin = s.rfind("<BUTTONINST>", at);
    if (begin == std::string::npos || begin < from) return false;
    size_t unused;
    return Element(s, "BUTTONINST", begin, limit, unused, end);
}

// sets <tag>...</tag> inside [begin, end) to value; false when the tag is not there
bool SetValue(std::string& s, const std::string& tag, const std::string& value, size_t begin, size_t end) {
    size_t b, e;
    if (!Element(s, tag, begin, end, b, e)) return false;
    s.replace(b, e - b, "<" + tag + ">" + value + "</" + tag + ">");
    return true;
}

bool SetNeighbor(std::string& s, const char* page_name, const std::string& button, const std::string& side,
                 const std::string& value) {
    size_t page = s.find(std::string("<NAME>") + page_name + "</NAME>");
    size_t limit = s.find("</PAGE>", page), b, e, nb, ne;
    return Button(s, button, page, limit, b, e) && Element(s, "NEIGHBORS", b, e, nb, ne) && SetValue(s, side, value, nb, ne);
}

// the page with the addition's button, reached from the buttons beside it
bool AddButton(std::string& s, const Addition& a) {
    size_t page = s.find(std::string("<NAME>") + a.page + "</NAME>");
    if (page == std::string::npos) return false;
    size_t limit = s.find("</PAGE>", page);
    if (limit == std::string::npos) return false;
    if (s.find(std::string("<NAME>") + a.name + "</NAME>", page) < limit) return false;  // there already
    size_t b, e;
    if (!Button(s, a.copy_of, page, limit, b, e)) return false;
    size_t next = s.find('<', e);  // the line break the file uses between elements
    if (next == std::string::npos) return false;
    std::string gap = s.substr(e, next - e), added = s.substr(b, e - b);
    bool ok = SetValue(added, "NAME", a.name, 0, added.size());
    ok = ok && SetValue(added, "POSITION", a.position, 0, added.size());
    ok = ok && SetValue(added, "LABEL", a.label, 0, added.size());
    ok = ok && SetValue(added, "DEFAULT", "0", 0, added.size());
    ok = ok && SetValue(added, "UP", a.up, 0, added.size()) && SetValue(added, "DOWN", a.down, 0, added.size());
    ok = ok && SetValue(added, "LEFT", a.left, added.find("<NEIGHBORS>"), added.size());
    ok = ok && SetValue(added, "RIGHT", a.right, added.find("<NEIGHBORS>"), added.size());
    if (!ok) return false;
    s.insert(e, gap + added);
    for (const char* from : a.above)
        if (from && !SetNeighbor(s, a.page, from, a.reached_up ? "UP" : "DOWN", a.name)) return false;
    return true;
}

// guest memory read from host threads while the game runs: nothing may fault
bool Mapped(uint32_t va) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION mbi{};
    return va >= 0x10000 && VirtualQuery(kernel::HostPtr(va), &mbi, sizeof(mbi)) && mbi.State == MEM_COMMIT &&
           !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
#else
    return va >= 0x10000 && mem::IsCommitted(va);  // Linux: by the kernel's own record of the guest's pages
#endif
}
uint32_t Read32(uint32_t va) {
    return Mapped(va) && Mapped(va + 3) ? *static_cast<const uint32_t*>(kernel::HostPtr(va)) : 0;
}
// the game's std::string at va (4 bytes, then 16 of text or a pointer to it, the length, the capacity) against text
bool StringIs(uint32_t va, const char* text) {
    size_t n = std::strlen(text);
    if (Read32(va + 0x14) != n) return false;
    uint32_t at = Read32(va + 0x18) < 16 ? va + 4 : Read32(va + 4);
    return Mapped(at) && Mapped(at + uint32_t(n)) && !std::memcmp(kernel::HostPtr(at), text, n);
}

}  // namespace

void Install() {
    fs::path out_dir = app::DataDir() / "cache" / "menu";
    for (const char* language : kLanguages) {
        for (const Addition& a : kAdditions) {
            std::string device = std::string("\\Device\\CdRom0\\Menu\\") + language + "\\" + a.package;
            std::vector<uint8_t> file;
            if (!kernel::ReadGameFile(device, file)) continue;
            std::string text(file.begin(), file.end());
            if (!AddButton(text, a)) {
                LOGW("game menu: %s has no %s page to add to, left as it is", device.c_str(), a.page);
                continue;
            }
            fs::path out = out_dir / language / a.package;
            std::error_code ec;
            fs::create_directories(out.parent_path(), ec);
            std::ofstream f(out, std::ios::binary | std::ios::trunc);
            f.write(text.data(), std::streamsize(text.size()));
            f.close();
            if (!f) {
                LOGW("game menu: cannot write %s", out.string().c_str());
                continue;
            }
            kernel::RedirectFile(device, out.string());
            LOGI("game menu: %s entry added to %s", a.label, device.c_str());
        }
    }
}

// The menu manager at *0x5B35F4 keeps its open pages on a stack at +0x10: entries of 8 bytes at +4, their count at
// +0x10. A page has its name at +4 and the widget under the cursor at +0x3C; a widget has its name at +8.
Entry Focused() {
    uint32_t manager = Read32(0x5B35F4);
    if (!manager) return Entry::None;
    uint32_t stack = manager + 0x10, count = Read32(stack + 0x10), entries = Read32(stack + 4);
    if (!count || count > 64 || !entries) return Entry::None;
    uint32_t page = Read32(entries + (count - 1) * 8);
    uint32_t focus = page ? Read32(page + 0x3C) : 0;
    if (!focus) return Entry::None;
    for (const Addition& a : kAdditions)
        if (StringIs(page + 4, a.page) && StringIs(focus + 8, a.name)) return a.entry;
    return Entry::None;
}

}  // namespace game_menu
