# Prince of Persia: Warrior Within - XBE Recomp

An unofficial native PC port, for Windows and Linux, of the original Xbox version of Prince of Persia: Warrior
Within, made by static recompilation with the [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp) tool.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> [!NOTE]
> This project does not include any game assets or game code. You must provide the files from your own legally
> acquired copy of the game to build and play.

![Title screen](docs/title.png)
![Gameplay](docs/gameplay.png)

## Status

Work in progress. The game boots, its menus work and the opening level is playable. Later levels and controllers have had
little or no testing, and of the languages only English and German have been tried, briefly.

## Features

- **Recomp settings panel** - F1, BACK + START, or the Recomp entry added to the game's own Options menu. Its Default
  button puts every setting back to what a new install has. On a controller, LB and RB change the page and B closes it.
- **HUD opacity** - fades the health and sand medallion, from 100% (as the game draws it) to 0% (hidden). Hints,
  subtitles and menus are left alone.
- **Language** - English, French, Spanish, Italian, German or Dutch, as far as your copy of the game has them. The
  game reads it when it starts. Portuguese, Russian, Chinese, Japanese and Korean are listed as placeholders: the
  game was not made in them and plays in English.
- **Display** - fullscreen, borderless or windowed at any resolution.
- **Widescreen** - the picture fills the screen whatever its shape, 16:9 to 32:9. The height is what a 4:3 television
  shows and the sides gain what there is room for. The game's own 16:9 mode zooms the camera out instead.
- **Camera** - field of view (80 to 140%), speed (20 to 100% of the game's own, which its camera does not go past) and
  inversion.
- **HUD layout and size** - at the edges of a wide picture or where a 4:3 television has it, 50 to 150%.
- **Hold to skip films** - hold A, B or Start for a moment to skip any film; a stray press does not lose it.
- **Fast loading** - a loading screen closes once the level is loaded, not when its film has run out: about half a second
  instead of seven. Off: as on the console.
- **HDR** - HDR10 output with paper white and peak brightness sliders (Direct3D 12, with Windows HDR on).
- **High frame rates** - 60, 120, 144 fps or more instead of the console's 30.
- **Graphics** - Direct3D 12 or Vulkan (without HDR and anti-aliasing), from the next start; render scale, vertical sync, frame rate cap and anisotropic filtering.
- **Bloom** - Off, Original (the console's resolution), High (twice that, the default) or Very High (four times).
- **Soft focus** - on or off (the default): the blurred copy of the picture the game lays over itself.
- **Anti-aliasing** - Off or [SMAA](https://github.com/iryoku/smaa) (its source and licence: `third_party/smaa`),
  which smooths jagged edges over the finished picture. Direct3D 12 only.
- **Console contrast** - on (the default): shadows darkened as the console showed them; off: the picture as the
  game drew it.
- **No compile stutter** - compiled shaders and the list of pipelines are kept in `cache`, so only the first run
  makes them, in the background. `async_shaders = false` in `settings.toml` makes draws wait for them instead.
  A release can also carry a seed, `shaders.seed` and `pipelines.seed` beside the exe: the shaders and pipelines of a
  game played before the release, so that a first run has them ready too and nothing blinks out while it is made.
- **Mods** - the PoP Mod Manager's `.jtmod` files made for Warrior Within, in the `mods` folder beside the
  program: each is turned on or off for the next start (at first only Essential Fixes is on), and a button opens the folder. The game's
  own files are never changed: the parts a mod replaces are put together in memory as the game starts
  (`src/common/mods.cpp`). Mods are made from the PC version. Those that change the game's objects work here; the ones
  that replace scripts, which the Xbox version has built into the program, or bring models, animations or whole new
  files in the PC version's format can't be used, and the page says why. "Unbreakable Weapons" changes scripts too, and
  works because the port has the same change of its own. Included, by Simulatte, from
  [SimulattePoPMods](https://github.com/kaminoer/SimulattePoPMods): Warrior Within Essential Fixes (in part: without
  its sounds, its one script and the prince's teeth), Library skybox fix and Unbreakable Weapons.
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

## Linux

The Linux build is a native program: an SDL window, the Vulkan renderer and SDL audio, on X11 or Wayland. It needs
a 64-bit x86 PC, a graphics driver with Vulkan 1.3, and the `clang` compiler installed (`sudo apt install clang`,
`sudo dnf install clang` or `sudo pacman -S clang`): as on Windows, the first start builds the game's code from
your own copy, here into `PoPWW.so`, which takes a few minutes.

Everything works as on Windows except what belongs to the Direct3D 12 renderer or to Windows itself: HDR output,
SMAA anti-aliasing, the shader and pipeline cache, texture packs and texture dumps are not there yet. The settings
panel leaves those out.

It was developed and tested on Ubuntu under WSL with a software Vulkan driver; a run on a Linux PC with a real
graphics card has not been done yet.

## Launchers and command line

- `PoPWW.exe --game <path>` (or `--game=<path>`) starts the game from a copy anywhere on the PC: its disc image, or
  the folder holding `default.xbe`. Without it the game is looked for in the `assets` folder, as before.
- `PoPWW.exe --prepare --game=<path>` builds the game's code without a window, printing `progress` lines, and exits.
- On Linux the program is `PoPWW` and takes the same arguments.
- Everything the game writes (settings, saves in `hdd`, logs, crash dumps, caches, the built `PoPWW.dll`, or
  `PoPWW.so` on Linux) goes beside the exe. When the `RECOMPLAUNCHER_DATA` environment variable names a folder, it all goes there instead.
- Each log begins with the release that wrote it. When the game shows no frame for 20 seconds, the log says so and
  lists where every game thread stopped, so a report of a freeze carries the place; F3 writes the same list on demand.
- `recomplauncher.json` describes all of this to [RecompLauncher](https://recomplauncher.com). `release.bat` packs it
  at the top of `WarriorWithin-Recompiled-v<version>-Windows-x64.zip`, the version being the one in
  the `VERSION` file.

## Shader seed

`shaders.seed` and `pipelines.seed` beside the exe hold compiled shaders and the list of pipelines. The game reads
from them what its own `cache` folder lacks. On the first start, and after an update of the seed or the graphics
driver, it makes the pipelines before the game goes on, with a progress bar; on later starts it makes them while the
title starts (Direct3D 12 only; the Vulkan renderer has no shader cache). To record them, put an empty file named `record-shaders.txt` beside the exe
(or set the `XBE_SHADER_RECORD` environment variable) and play: each time the game starts and each time it closes,
this PC's `cache` is written beside the exe as the two files, added to a seed already there. Copy them to the `seed`
folder of this repository and `release.bat` packs them into the zip. A seed stays good until the SDK's shader
generator changes; entries it no longer matches are skipped. `XBE_NO_SHADER_CACHE` turns the cache and the seed off.

## Building

1. Clone this repository.
2. Put your game files in the `assets` folder: `default.xbe` with the game's folders beside it, or the disc image.
3. Install Visual Studio 2022 with **Desktop development with C++**, **C++ Clang tools for Windows** and
   **C++ CMake tools for Windows** (`build.bat` offers to add the last two), and [Git](https://git-scm.com/).
4. Run `build.bat`. It fetches the SDK at the commit this port was built on, applies `patches/sdk.patch` (this
   port's changes to the SDK's runtime) and builds. The first build recompiles the game and takes a while.
   The exe is written to `out\build\release`.

On Linux, with the game files in `assets` as above: install `clang`, `lld`, `cmake`, `ninja` and `git` plus the
X11 and Wayland development packages SDL is built against (`build.sh` lists them for Debian, Fedora and Arch when
something is missing), then run `./build.sh`. The program is written to `out/build/linux-release`, and
`./release.sh` packs it as `WarriorWithin-Recompiled-v<version>-Linux-x64.tar.gz`.

## Layout

- `src/game` - hooks into the game's code.
- `src/common` - the settings panel, keyboard controls and the entries added to the game's menus.
- `config/game.toml` - the recompiler's configuration and the addresses of the XDK functions in the game.
- `patches/sdk.patch` - changes to the SDK: HDR output, shadow map and glow fixes, frame pacing, push buffer support,
  and the Linux port of its runtime.
- `tools` - scripts used while developing.

## Credits

- [Xbox XBE Recomp](https://github.com/TGP482/XboxXBE-Recomp), the recompiler and runtime this is built on.
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) for the overridable function layout and instruction hooks.
- [Zydis](https://github.com/zyantific/zydis) for decoding x86 instructions,
  [toml++](https://github.com/marzer/tomlplusplus) for the configs, [Dear ImGui](https://github.com/ocornut/imgui)
  for the settings overlay and [SDL](https://github.com/libsdl-org/SDL) for the window, input and controllers.

Prince of Persia is a trademark of Ubisoft. This project is not affiliated with or endorsed by Ubisoft or Microsoft.

## License

This port is under the [MIT license](LICENSE). It is built on
[XboxXBE-Recomp](https://github.com/TGP482/XboxXBE-Recomp) by TGP482, also MIT.
SMAA keeps its own license (`third_party/smaa/LICENSE.txt`), and so do the other libraries the program is built with
(`THIRD_PARTY.txt` in each release).

The license does not cover the mods in `mods/`, which belong to their authors, or anything that comes from the game
itself, which belongs to Ubisoft.
