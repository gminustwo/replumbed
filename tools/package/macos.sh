#!/bin/bash
# Builds the macOS package on a Mac (Apple Silicon): build/dist/replumbed-<version>-macos-arm64.zip, with Replumbed.app in it.
#   tools/package/macos.sh GAME_ELF [build folder]
# GAME_ELF: the game's code for arm64 (tools/pc/build.py --arm64: build/host-arm64/game.elf), with game-coop.elf
# (the same with --coop) in the same folder. Needs Xcode's command line tools, cmake,
# ninja, python.org's Python 3.13 (PYTHON: another one), and
#   NSMB_SDL2_SOURCE, NSMB_ZSTD_SOURCE   the unpacked releases of SDL 2 and zstd
#   NSMB_NETDEPS                         online play's libraries (tools/pc/build_netdeps.sh with MACOS_MIN=13.0; made there when missing)
# In it: the program, the HD maker (tools/hd), RecompLauncher's setup file and the licenses. No game data: the player's own ROM
# has that. Signed ad hoc, not notarized. The program updates itself from this file (pc/frontend/update.cpp).
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
elf="$(cd "$(dirname "${1:?game.elf is missing}")" && pwd)/$(basename "$1")"
build="${2:-$HOME/replumbed-build/package}"
mkdir -p "$build" && build="$(cd "$build" && pwd)"
deps="${NSMB_NETDEPS:-$HOME/nsmb-netdeps}"
jobs="${JOBS:-$(sysctl -n hw.ncpu)}"
min=13.0
for v in NSMB_SDL2_SOURCE NSMB_ZSTD_SOURCE; do [ -e "${!v:-}" ] || { echo "$v is not set to what it needs" >&2; exit 1; }; done
[ -d "$deps/licenses" ] || MACOS_MIN=$min bash "$root/tools/pc/build_netdeps.sh" "$deps"

# (no folder of this Mac's in the program)
maps=""
for d in "$root" "$build" "$deps" "$NSMB_SDL2_SOURCE" "$NSMB_ZSTD_SOURCE" "$HOME"; do maps="$maps -ffile-prefix-map=$d=."; done
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_OSX_DEPLOYMENT_TARGET=$min -DCMAKE_OSX_ARCHITECTURES=arm64 \
      -DCMAKE_C_FLAGS="$maps" -DCMAKE_CXX_FLAGS="$maps" -DCMAKE_OBJC_FLAGS="$maps" -DCMAKE_ASM_FLAGS="$maps" -DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local" \
      -DNSMB_SDL2_SOURCE="$NSMB_SDL2_SOURCE" -DNSMB_ZSTD_SOURCE="$NSMB_ZSTD_SOURCE" -DNSMB_GAME_PROGRAM="$elf" -DNSMB_NETDEPS="$deps" > "$build/configure.txt"
grep -q "online play: yes" "$build/configure.txt" || { echo "online play is missing: $build/configure.txt" >&2; exit 1; }
ninja -C "$build" -j "$jobs" replumbed > "$build/build.txt" || { grep -E "error|ndefined" "$build/build.txt" | head -20; exit 1; }
PYTHON="${PYTHON:-/Library/Frameworks/Python.framework/Versions/3.13/bin/python3.13}" MACOSX_DEPLOYMENT_TARGET=$min \
    bash "$root/tools/hd/build.sh" "$build/hd-maker" > "$build/hd.txt" 2>&1 || { tail -20 "$build/hd.txt"; exit 1; }

number="$(sed -n 's/^set(NSMB_VERSION "\([^"]*\)").*/\1/p' "$root/CMakeLists.txt" | tr -d '\r')"
version="v$number$(sed -n 's/^set(NSMB_PLAYTEST "\([^"]*\)").*/\1/p' "$root/CMakeLists.txt" | tr -d '\r')"
app="$build/Replumbed.app"
c="$app/Contents"
rm -rf "$app"
mkdir -p "$c/MacOS" "$c/Resources/doc"
cp "$build/replumbed" "$c/MacOS/replumbed"
strip -x -S "$c/MacOS/replumbed"
cp -R "$build/hd-maker/hd" "$c/Resources/hd"
cp "$root/LICENSE" "$c/Resources/doc/LICENSE-GPL-3.0.txt"
for f in "$deps"/licenses/*; do cp "$f" "$c/Resources/doc/online-$(basename "$f")"; done
cp "$NSMB_ZSTD_SOURCE/LICENSE" "$c/Resources/doc/zstd-LICENSE.txt"
cp "$NSMB_SDL2_SOURCE/LICENSE.txt" "$c/Resources/doc/SDL2-LICENSE.txt"
iconset="$build/replumbed.iconset"
rm -rf "$iconset"; mkdir -p "$iconset"
for s in 16 32 64 128 256 512; do
    sips -z $s $s "$root/pc/icon/icon.png" --out "$iconset/icon_${s}x${s}.png" > /dev/null
    if [ $s -gt 16 ]; then cp "$iconset/icon_${s}x${s}.png" "$iconset/icon_$((s / 2))x$((s / 2))@2x.png"; fi
done
rm "$iconset/icon_64x64.png"
iconutil -c icns "$iconset" -o "$c/Resources/replumbed.icns"
cat > "$c/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key><string>en</string>
  <key>CFBundleExecutable</key><string>replumbed</string>
  <key>CFBundleIconFile</key><string>replumbed</string>
  <key>CFBundleIdentifier</key><string>io.github.gminustwo.replumbed</string>
  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
  <key>CFBundleName</key><string>Replumbed</string>
  <key>CFBundleDisplayName</key><string>Replumbed</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$number</string>
  <key>CFBundleVersion</key><string>$number</string>
  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
  <key>LSMinimumSystemVersion</key><string>$min</string>
  <key>LSArchitecturePriority</key><array><string>arm64</string></array>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSLocalNetworkUsageDescription</key><string>To play together with others on your network.</string>
  <key>NSHumanReadableCopyright</key><string>GPL 3.0 or later. Not affiliated with Nintendo.</string>
</dict>
</plist>
EOF
# Nothing from outside the app or the system, nothing newer than the minimum, no folder of this Mac's.
inside='^(@rpath/|@loader_path/|@executable_path/|/usr/lib/|/System/Library/)'
code="$c/MacOS/replumbed $(find "$c/Resources/hd" -type f \( -name '*.dylib' -o -name '*.so' -o -name Python -o -name nsmb-hd \) | tr '\n' ' ')"
for f in $code; do
    outside="$(otool -arch arm64 -L "$f" | tail -n +2 | awk '{print $1}' | grep -v -E "$inside" || true)"
    [ -z "$outside" ] || { echo "$f loads a library outside the app or the system: $outside" >&2; exit 1; }
    m="$(otool -arch arm64 -l "$f" | awk '/LC_BUILD_VERSION/ {b=1} b && /minos/ {print $2; exit}')"
    [ "$(printf '%s\n%s\n' "$m" "$min" | sort -V | tail -1)" = "$min" ] || { echo "$f is built for macOS $m, newer than $min" >&2; exit 1; }
done
if grep -rlaF -e "$HOME" -e "$root" "$app"; then echo "folders of this Mac are in these files" >&2; exit 1; fi
codesign --force --sign - "$app"
codesign --verify --strict "$app"

work="$build/zip"
rm -rf "$work"; mkdir -p "$work" "$root/build/dist"
cp "$root/recomplauncher.json" "$work/"   # (RecompLauncher sets the game up from it, and only reads it in here)
mv "$app" "$work/"
out="$root/build/dist/replumbed-$version-macos-arm64.zip"
rm -f "$out"
ditto -c -k --norsrc "$work" "$out"
ls -la "$out"
