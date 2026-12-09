#pragma once

// The recomp settings panel, drawn over the game.
namespace menu {

// settings of this port kept in the settings file beside the runtime's own
struct Options {
    bool skip_intros = true;  // drop the three logo movies at boot
    bool skip_opening = true;  // drop the story movie a new game opens with (CINE0100.BIK)
};
Options& Opt();

bool Open();
void Toggle();          // any thread
// the question before the game closes, from the game's own Exit Game entry: up or taken down; any thread
void AskExit(bool ask);
bool AskingExit();

void Draw(double fps);  // GameInfo::ui

}  // namespace menu
