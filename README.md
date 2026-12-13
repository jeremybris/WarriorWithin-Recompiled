# Prince of Persia: Warrior Within - XBE Recomp

An unofficial native PC port of the original Xbox version of Prince of Persia: Warrior Within, made by static
recompilation with the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> [!NOTE]
> This project does not include any game assets or game code. You must provide the files from your own legally
> acquired copy of the game to build and play.

![Title screen](docs/title.png)
![Gameplay](docs/gameplay.png)

## Status

Work in progress. The game boots, its menus work and the opening level is playable. Later levels, controllers and
languages other than English have had little or no testing.

## Features

- **Recomp settings panel** - F1, BACK + START, or the Recomp entry added to the game's own Options menu. Its Default
  button puts every setting back to what a new install has.
- **Display** - fullscreen, borderless or windowed at any resolution, with widescreen (16:9) support.
- **HDR** - HDR10 output with paper white and peak brightness sliders (Direct3D 12, with Windows HDR on).
- **High frame rates** - 60, 120, 144 fps or more instead of the console's 30.
- **Graphics** - render scale, vertical sync, frame rate cap and anisotropic filtering.
- **Bloom** - Off, Original (the console's resolution), High (twice that, the default) or Very High (four times).
  Direct3D 12 only.
- **Soft focus** - on or off: the blurred copy of the picture the game lays over itself. Direct3D 12 only.
- **Anti-aliasing** - Off or [SMAA](https://github.com/iryoku/smaa) (its source and licence: `third_party/smaa`),
  which smooths jagged edges over the finished picture. Direct3D 12 only.
- **Console contrast** - on: shadows darkened as the console showed them; off (the default): the picture as the
  game drew it.
- **No compile stutter** - compiled shaders and the list of pipelines are kept in `cache`, so only the first run
  makes them, in the background. `async_shaders = false` in `settings.toml` makes draws wait for them instead.
- **Exit Game** - an entry added to the main menu and the pause menu that closes the game.
- **Skip intro videos**.
- **Keyboard controls** alongside controllers.

![Settings panel](docs/settings.png)

The console ran the game at 30 frames per second, with a time step fixed to that rate. Here the time step follows the
real frame time, so the game plays at the same speed at any frame rate: the frame rate cap of the settings decides
(60 by default). A cap of 30 gives the console's pace.

## Keyboard

| Key | Action |
| --- | --- |
| W A S D | Move (Ctrl to walk) |
| Arrow keys | Camera |
| Space | A: jump, roll, confirm |
| L | B: action, cancel |
| J | X: primary weapon |
| K | Y: secondary weapon, pick up |
| Q | Left trigger: sand powers |
| Shift | Right trigger: block, wall run |
| E / R | Black / White |
| T F G H | D-pad |
| Enter or Esc | Start |
| Backspace or Tab | Back |
| F1 | Recomp settings |

## Launchers and command line

- `PoPWW.exe --game <path>` (or `--game=<path>`) starts the game from a copy anywhere on the PC: its disc image, or
  the folder holding `default.xbe`. Without it the game is looked for in the `assets` folder, as before.
- `PoPWW.exe --prepare --game=<path>` builds the game's code without a window, printing `progress` lines, and exits.
- Everything the game writes (settings, saves in `hdd`, logs, crash dumps, caches, the built `PoPWW.dll`) goes beside
  the exe. When the `RECOMPLAUNCHER_DATA` environment variable names a folder, it all goes there instead.
- Each log begins with the release that wrote it. When the game shows no frame for 20 seconds, the log says so and
  lists where every game thread stopped, so a report of a freeze carries the place; F3 writes the same list on demand.
- `recomplauncher.json` describes all of this to [RecompLauncher](https://recomplauncher.com). `release.bat` packs it
  at the top of `WarriorWithin-Recompiled-v<version>-Windows-x64.zip`, the version being the one in
  the `VERSION` file.

## Building

1. Clone this repository.
2. Put your game files in the `assets` folder: `default.xbe` with the game's folders beside it, or the disc image.
3. Install Visual Studio 2022 with **Desktop development with C++**, **C++ Clang tools for Windows** and
   **C++ CMake tools for Windows** (`build.bat` offers to add the last two), and [Git](https://git-scm.com/).
4. Run `build.bat`. It fetches the SDK at the commit this port was built on, applies `patches/sdk.patch` (this
   port's changes to the SDK's runtime) and builds. The first build recompiles the game and takes a while.
   The exe is written to `out\build\release`.

## Layout

- `src/game` - hooks into the game's code.
- `src/common` - the settings panel, keyboard controls and the entries added to the game's menus.
- `config/game.toml` - the recompiler's configuration and the addresses of the XDK functions in the game.
- `patches/sdk.patch` - changes to the SDK: HDR output, shadow map and glow fixes, frame pacing, push buffer support.
- `tools` - scripts used while developing.

## Credits

- [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this is built on.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions,
  [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui)
  for the settings overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.

Prince of Persia is a trademark of Ubisoft. This project is not affiliated with or endorsed by Ubisoft or Microsoft.
