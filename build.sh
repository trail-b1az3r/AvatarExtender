#!/usr/bin/env bash
# Builds the mod and packs AvatarExtender-b<BUILD>.qmod, where BUILD is the build's number (CI gives its run number; "local" otherwise). Needs qpm2, CMake, Ninja and the Android NDK (qpm2 ndk resolve -d).
set -euo pipefail
cd "$(dirname "$0")"

[ -d extern/includes ] || qpm2 restore
[ -f ndkpath.txt ] || qpm2 ndk resolve -d

cmake -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -B build "$@" . > /dev/null
cmake --build build

out="AvatarExtender-b${BUILD:-local}.qmod"
rm -f AvatarExtender-b*.qmod AvatarExtender.qmod
qpm2 qmod zip
mv AvatarExtender.qmod "$out"
echo "Built $(pwd)/$out"
