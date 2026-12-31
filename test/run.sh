#!/usr/bin/env bash
# Tests what can be tested without the game. src/main.cpp runs in a stand-in for it. Give it avatars to see what is set up in them: test/run.sh some.avatar
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
# Every header of the game is the stand-in
for header in $(sed -n 's/^#include "\(.*\/.*\)"/\1/p' "$here/src/main.cpp"); do mkdir -p "$work/game/$(dirname "$header")"; echo '#include "game/game.hpp"' > "$work/game/$header"; done
flags="-std=c++20 -O1 -g -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -I$here/include -I$here/test -I$work/game -DHUMAN=\\\"$here/test/highsaber.txt\\\""
printf '%s\n' "$here"/test/{physics,game,share}_test.cpp "$here"/src/share.cpp "$here"/src/{unpack,bundle,physics,hands,figure,settings}.cpp | xargs -P 4 -I{} sh -c 'g++ '"$flags"' -c {} -o "'"$work"'/$(basename {}).o"'
for test in physics game; do g++ -fsanitize=address,undefined "$work/${test}_test.cpp.o" "$work"/{unpack,bundle,physics,hands,figure,settings}.cpp.o -o "$work/run_$test" -lz; done
g++ -fsanitize=address,undefined "$work/share_test.cpp.o" "$work/share.cpp.o" -o "$work/run_share"
"$work/run_share"
"$work/run_physics" "$@"
# What the game has stays till the end
ASAN_OPTIONS=detect_leaks=0 "$work/run_game" "$@"
