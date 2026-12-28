#!/bin/sh
# ./release.sh: packs the Linux build as WarriorWithin-Recompiled-v<version>-Linux-x64.tar.gz, the version being the
# one in the VERSION file. No game code goes in: the first start builds it from the player's copy.
set -e
cd "$(dirname "$0")"
exe=PoPWW
out=out/build/linux-release
version=$(head -n 1 VERSION | tr -d '\r')
name="WarriorWithin-Recompiled-v$version-Linux-x64"
# always: a program left from an earlier version must not be packed under the new name
./build.sh
sdk=$(head -n 1 "$out/sdk_dir.txt")
stage="$out/release/$name"
rm -rf "$out/release"
# an empty assets folder beside the program, where the game (files or .iso) goes
mkdir -p "$stage/assets"
cp "$out/$exe" "$out/libdxcompiler.so" "$out/libdxil.so" README.md LICENSE "$sdk/THIRD_PARTY.txt" "$stage/"
# for the menu's Mods page
cp -r mods "$stage/"
# the compiler folder without its work folder
mkdir "$stage/compiler"
for item in "$out"/compiler/*; do
    [ "$(basename "$item")" = work ] || cp -r "$item" "$stage/compiler/"
done
tar -C "$out/release" -czf "$name.tar.gz" "$name"
echo "$name.tar.gz"
