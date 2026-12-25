// The recomp menu's Mods page. The same file in the ports of Warrior Within and The Two Thrones.
#include <algorithm>
#include <string>
#include <vector>

#include <imgui.h>

#include "app/app.h"
#include "mods.h"

namespace mods {

bool Page(float width) {
    constexpr ImVec4 kDim{0.62f, 0.60f, 0.58f, 1.0f}, kWarn{0.95f, 0.66f, 0.30f, 1.0f}, kGood{0.55f, 0.80f, 0.50f, 1.0f};
    static std::string shown;  // the mod the cursor or the mouse is on: described below the list
    const std::vector<Row> rows = Rows();
    const Row* about = nullptr;
    bool changed = false;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextColored(kDim, "Changes here apply the next time the game starts.");
    // turned to just now: the controller's cursor goes to the first mod, which the panel can't put it on by itself
    static int last = -2;
    const bool fresh = ImGui::GetFrameCount() > last + 1;
    last = ImGui::GetFrameCount();
    const float line = ImGui::GetFrameHeightWithSpacing(), edges = ImGui::GetStyle().WindowPadding.y * 2 + 2, text = ImGui::GetTextLineHeightWithSpacing();
    if (rows.empty()) {
        ImGui::TextUnformatted("There are no mods for this game in the mods folder.");
    } else {
        ImGui::BeginChild("##mods", ImVec2(width, line * float(std::clamp<size_t>(rows.size(), 2, 5)) + edges), ImGuiChildFlags_Border | ImGuiChildFlags_NavFlattened);
        for (const Row& r : rows) {
            ImGui::PushID(r.file.c_str());
            if (fresh && &r == &rows.front()) ImGui::SetKeyboardFocusHere();
            bool on = r.on && r.usable;
            const std::string name = r.name + (r.version.empty() ? "" : "  " + r.version);
            // one that can't be used keeps its place under the cursor, so that the reason can be read
            if (!r.usable) ImGui::PushStyleColor(ImGuiCol_Text, kDim);
            if (ImGui::Checkbox(name.c_str(), &on) && (r.usable || r.on)) {
                Set(r.file, on && r.usable);
                changed = true;
            }
            if (!r.usable) ImGui::PopStyleColor();
            if (ImGui::IsItemFocused() || ImGui::IsItemHovered()) shown = r.file;
            const char* state = !r.usable ? "can't be used" : r.on != r.running ? (r.on ? "on at the next start" : "off at the next start") : r.on ? "on" : "";
            if (*state) {
                ImGui::SameLine(0, ImGui::GetFontSize());
                ImGui::TextColored(!r.usable ? kDim : r.on != r.running ? kWarn : kGood, "%s", state);
            }
            ImGui::PopID();
        }
        ImGui::EndChild();
        for (const Row& r : rows)
            if (r.file == shown) about = &r;
        if (!about) about = &rows.front();
        // of one height, so that the panel doesn't change its own as the cursor moves
        ImGui::BeginChild("##about", ImVec2(width, text * 7), ImGuiChildFlags_None, ImGuiWindowFlags_NoNav);
        ImGui::PushTextWrapPos(0);
        if (!about->author.empty()) ImGui::TextColored(kDim, "%s, by %s", about->name.c_str(), about->author.c_str());
        else ImGui::TextColored(kDim, "%s", about->name.c_str());
        if (!about->problem.empty()) ImGui::TextColored(kWarn, "%s", about->problem.c_str());
        if (!about->note.empty()) ImGui::TextColored(kWarn, "%s", about->note.c_str());
        if (!about->about.empty()) ImGui::TextUnformatted(about->about.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
    }
    if (ImGui::Button("Open the mods folder")) app::OpenFolder(Folder());
    ImGui::SameLine();
    ImGui::TextColored(kDim, "It takes .jtmod files made for this game");
    ImGui::PopTextWrapPos();
    return changed;
}

}  // namespace mods
