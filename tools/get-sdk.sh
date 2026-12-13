#!/bin/sh
# Fetches the Xbox XBE Recomp SDK into sdk/ at the commit this port was built on and applies patches/sdk.patch,
# the changes this port makes to it. build.sh runs this when sdk/ is missing.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
sdk="$root/sdk"
commit=4a07436b53b8b7ce2a9b06b0f06f6f14fdf48294
if [ -f "$sdk/cmake/XbeRecomp.cmake" ]; then echo "sdk/ is already there"; exit 0; fi
git clone -c core.autocrlf=false https://github.com/TGP482/XboxXBE-Recomp.git "$sdk"
git -C "$sdk" checkout --quiet "$commit"
# the SDK's files end their lines the Windows way and the patch does not say so
git -C "$sdk" apply --whitespace=nowarn --ignore-whitespace "$root/patches/sdk.patch"
echo "SDK ready in $sdk"
