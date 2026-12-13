#!/bin/sh
# release.sh [version]: THUG2-Linux-x64.tar.gz, or with a version (release.sh v1.0.0) THUG2-v1.0.0-Linux-x64.tar.gz
# The build runs on the glibc and libstdc++ of the system it was made on and newer ones: make a release on an older
# distribution so it runs on more systems.
set -e
GAME_EXE=THUG2
cd "$(dirname "$0")"
# OUT names another build folder, such as one made on the older distribution
OUT="${OUT:-out/build/linux}"
TAR="$GAME_EXE-Linux-x64.tar.gz"
[ -n "$1" ] && TAR="$GAME_EXE-$1-Linux-x64.tar.gz"
[ -x "$OUT/$GAME_EXE" ] || ./build.sh
SDK="$(cat "$OUT/sdk_dir.txt")"
# an empty assets folder beside the program, where the game (files or .iso) goes; the compiler folder without its work
# folder: no game code goes in the archive, the first start builds it
STAGE="$OUT/release/$GAME_EXE"
rm -rf "$OUT/release"
mkdir -p "$STAGE/assets" "$STAGE/compiler"
cp "$OUT/$GAME_EXE" "$OUT/libdxcompiler.so" recomplauncher.json README.md "$SDK/THIRD_PARTY.txt" "$STAGE/"
cp -r "$OUT/compiler/xbe_recomp" "$OUT/compiler/config" "$OUT/compiler/include" "$OUT/compiler/xdk" "$STAGE/compiler/"
strip "$STAGE/$GAME_EXE" "$STAGE/compiler/xbe_recomp"
rm -f "$TAR"
tar -C "$OUT/release" -czf "$TAR" "$GAME_EXE"
echo "$TAR"
