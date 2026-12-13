#!/bin/sh
# Linux build: ./build.sh, with the game's files in assets/ (default.xbe and the game's folders beside it).
# Needs clang, lld, cmake, ninja and git, plus the X11 and Wayland development packages SDL is built against.
set -e
cd "$(dirname "$0")"
title="Prince of Persia Warrior Within"
xbe=default.xbe
exe=PoPWW
out=out/build/linux-release
fail() { printf '\n  BUILD FAILED. %s\n\n' "$1"; exit 1; }

printf '\n  %s - build\n  ================================================\n\n' "$title"
[ -f "assets/$xbe" ] || fail "Put the full game files in $(pwd)/assets first: $xbe with the game's folders beside it."

echo "[1/3] Toolchain"
missing=
for tool in clang++ ld.lld cmake ninja git; do command -v "$tool" >/dev/null 2>&1 || missing="$missing $tool"; done
if [ -n "$missing" ]; then
    echo "      missing:$missing"
    echo "      Debian, Ubuntu:  sudo apt install clang lld cmake ninja-build git pkg-config libx11-dev libxext-dev \\"
    echo "                         libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxkbcommon-dev \\"
    echo "                         libwayland-dev wayland-protocols libegl-dev libpulse-dev libasound2-dev libudev-dev \\"
    echo "                         libdbus-1-dev libdecor-0-dev"
    echo "      Fedora:          sudo dnf install clang lld cmake ninja-build git libX11-devel libXext-devel \\"
    echo "                         libXrandr-devel libXcursor-devel libXi-devel libXfixes-devel libXScrnSaver-devel \\"
    echo "                         libxkbcommon-devel wayland-devel wayland-protocols-devel mesa-libEGL-devel \\"
    echo "                         pulseaudio-libs-devel alsa-lib-devel systemd-devel dbus-devel libdecor-devel"
    echo "      Arch:            sudo pacman -S clang lld cmake ninja git libx11 libxext libxrandr libxcursor libxi \\"
    echo "                         libxfixes libxss libxkbcommon wayland wayland-protocols libpulse alsa-lib libdecor"
    fail "Install them, then run this again."
fi
echo "      $(clang++ --version | head -n 1)"
if [ ! -f sdk/cmake/XbeRecomp.cmake ]; then
    echo "      Fetching the SDK"
    sh tools/get-sdk.sh || fail "The SDK could not be fetched."
fi

echo "[2/3] XDK symbols"
cmake --preset linux-release >/dev/null || fail "CMake could not configure the build."
if grep -q '^\[symbols\]' config/game.toml 2>/dev/null; then
    echo "      config/game.toml already written"
else
    cmake --build "$out" --target xbe_symbols >/dev/null || fail "xbe_symbols did not build."
    sdk=$(head -n 1 "$out/sdk_dir.txt")
    mkdir -p config
    "$out/xbe_symbols" "assets/$xbe" "$sdk/xdk" --library "$exe.dll" --out config/game.toml || fail "No symbols."
fi

echo "[3/3] Game code"
echo "      first build recompiles $xbe, expect 30 to 90 minutes ..."
cmake --build "$out" || fail "Read the last message above."
# the executable takes a code library older than itself as stale: keep the library the newer of the two
touch "$out/$exe.so"

printf '\n  %s built.\n  %s/%s\n\n' "$title" "$out" "$exe"
