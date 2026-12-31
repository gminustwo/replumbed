#!/bin/bash
# The Android app: build/dist/replumbed-<version>-android-arm64.apk. On a PC or a Mac with the Android SDK (NDK 27.3) and a JDK 17 or later:
#   tools/package/android.sh GAME_ELF
# GAME_ELF: the game's program for arm64 (tools/pc/build.py --arm64 -o ...), the same one as in the macOS app; game-coop.elf
# (with --coop) is in the same folder.
# Needs in the environment: ANDROID_HOME, JAVA_HOME, NSMB_SDL2_SOURCE, NSMB_ZSTD_SOURCE (their sources), NSMB_NETDEPS (tools/pc/build_netdeps.sh
# with ANDROID_NDK), NSMB_HD_ANDROID (tools/hd/build_android.sh), and for a release NSMB_ANDROID_KEYSTORE and NSMB_ANDROID_KEYSTORE_PASS: always the same key, or phones refuse the update.
set -e
cd "$(dirname "$0")/../.."
[ -f "$1" ] || { echo "usage: $0 GAME_ELF"; exit 1; }
whole() { if command -v cygpath > /dev/null; then cygpath -am "$1"; else echo "$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; fi; }
for name in ANDROID_HOME JAVA_HOME NSMB_SDL2_SOURCE NSMB_ZSTD_SOURCE NSMB_NETDEPS NSMB_HD_ANDROID; do [ -d "${!name}" ] || { echo "$name is not set to a folder"; exit 1; }; done
export NSMB_GAME="$(whole "$1")" NSMB_SDL2="$(whole "$NSMB_SDL2_SOURCE")" NSMB_ZSTD="$(whole "$NSMB_ZSTD_SOURCE")"
export NSMB_NETDEPS="$(whole "$NSMB_NETDEPS")" NSMB_HD_ANDROID="$(whole "$NSMB_HD_ANDROID")"
[ -n "$NSMB_ANDROID_KEYSTORE" ] || echo "android: NSMB_ANDROID_KEYSTORE is not set: signed with this computer's debug key, which is not for a release"
# The licenses, in the APK's assets.
export NSMB_DOC="$(whole build)/android-doc"
rm -rf build/android-doc && mkdir -p build/android-doc/doc
cp LICENSE build/android-doc/doc/LICENSE-GPL-3.0.txt
for f in "$NSMB_HD_ANDROID"/licenses/*; do cp "$f" "build/android-doc/doc/hd-$(basename "$f")"; done
cp -r tools/hd/android/games build/android-doc/games               # (what the maker needs of each game)
for f in "$NSMB_NETDEPS"/licenses/*; do cp "$f" "build/android-doc/doc/online-$(basename "$f")"; done
cp "$NSMB_ZSTD/LICENSE" build/android-doc/doc/zstd-LICENSE.txt
cp "$NSMB_SDL2/LICENSE.txt" build/android-doc/doc/SDL2-LICENSE.txt
rm -f android/app/build/outputs/apk/release/*.apk
(cd android && bash ./gradlew --console=plain -q -Pnsmb.jobs="${JOBS:-8}" assembleRelease)
apk="$(ls android/app/build/outputs/apk/release/replumbed-*-android-arm64.apk)"
tools="$(ls -d "$ANDROID_HOME"/build-tools/* | sort -V | tail -1)"
signer() { "$JAVA_HOME/bin/java" -jar "$(whole "$tools/lib/apksigner.jar")" "$@"; }
signer verify --min-sdk-version 29 --print-certs "$apk" | grep -i "SHA-256" | head -1
# Nothing of this computer or of the game in it.
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
unzip -q "$apk" -d "$work"
ls "$work"/lib/arm64-v8a
user="$(basename "$HOME")"
if grep -rlaE -- "(Users|home)[/\\]+$user" "$work" | grep .; then echo "android: that has a folder of $user's in it"; exit 1; fi
mkdir -p build/dist
cp "$apk" build/dist/
ls -l "build/dist/$(basename "$apk")"
