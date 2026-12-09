#pragma once

// The game's own menus with buttons of the port's added: "Recomp" on the Options page, which opens the recomp
// settings panel, and "Exit Game" on the main menu and the pause menu, which closes the game.
// The menus are XML packages (D:\Menu\<language>\*.MGM) read into pages of named widgets; a button is added
// to a patched copy the game is given in place of the disc's file, which stays as it is.
namespace game_menu {

enum class Entry { None, Recomp, Exit };

void Install();   // before the game reads its menus: writes the patched packages and points the game at them
Entry Focused();  // the added button under the cursor on the page in front, if any; any thread

}  // namespace game_menu
