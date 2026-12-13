#!/bin/sh
# build.sh: builds the game on Linux into out/build/linux
set -e
GAME_TITLE="Tony Hawk's Underground 2 - XBE Recomp"
GAME_XBE=default.xbe
GAME_EXE=THUG2
cd "$(dirname "$0")"
OUT=out/build/linux
echo
echo "  $GAME_TITLE - build"
echo "  ================================================"
echo

fail() {
    echo
    echo "  BUILD FAILED. $1"
    echo
    exit 1
}

[ -f "assets/$GAME_XBE" ] || fail "Put the full game files in the assets folder first: it needs $GAME_XBE with the game's folders beside it."

echo "[1/3] Toolchain"
missing=
for tool in clang++ ld.lld cmake ninja git; do
    command -v "$tool" >/dev/null 2>&1 || missing="$missing $tool"
done
if [ -n "$missing" ]; then
    echo "      missing:$missing"
    echo "      Ubuntu or Debian:  sudo apt install clang lld cmake ninja-build git pkg-config libx11-dev libxext-dev"
    echo "                         libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev"
    echo "                         libxkbcommon-dev libwayland-dev libdecor-0-dev libpipewire-0.3-dev libpulse-dev"
    echo "                         libasound2-dev libudev-dev libdbus-1-dev"
    echo "      Fedora:            sudo dnf install clang lld cmake ninja-build git and the matching -devel packages"
    echo "      Arch:              sudo pacman -S clang lld cmake ninja git sdl3 (for SDL's build needs)"
    fail "Install the missing tools, then run this again."
fi
echo "      $(clang++ --version | head -n 1)"

echo "[2/3] XDK symbols"
cmake --preset linux >/dev/null || fail "The configure step failed: run cmake --preset linux to see why."
if grep -q '^\[symbols\]' config/game.toml 2>/dev/null; then
    echo "      config/game.toml already written"
else
    cmake --build "$OUT" --target xbe_symbols >/dev/null || fail "xbe_symbols did not build."
    mkdir -p config
    "$OUT/xbe_symbols" "assets/$GAME_XBE" "$(cat "$OUT/sdk_dir.txt")/xdk" --library "$GAME_EXE.dll" --out config/game.toml ||
        fail "Reading the game's XDK symbols failed."
fi

echo "[3/3] Game code"
echo "      the first build recompiles $GAME_XBE, expect several minutes ..."
cmake --build "$OUT" || fail "Read the last message above."

echo
echo "  $GAME_TITLE built."
echo "  $OUT/$GAME_EXE"
echo "  Start it with:  $OUT/$GAME_EXE --game=<your disc image or game folder>   (or with the game in $OUT/assets)"
echo
