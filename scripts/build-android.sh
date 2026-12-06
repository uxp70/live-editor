#!/usr/bin/env bash
# Builds dist/<mod id>-android64.geode for Android arm64 (Geode, GD 2.2091) on
# Linux x86_64 without installing anything system-wide: the Geode SDK, CLI,
# bindings and the Android NDK are downloaded into
# ${GEODE_BUILD_DIR:-<repo>/.build-cache} and reused.
#
# Needs: git, curl, unzip, python3, cmake and ninja. On Debian/Ubuntu:
#   sudo apt install git curl unzip python3 cmake ninja-build
#
# Every downloaded tool can be overridden by pointing these at existing copies:
#   GEODE_SDK_PATH, GEODE_BINDINGS_PATH, ANDROID_NDK_ROOT, GEODE_CLI
# A pre-set path is validated and then used as-is; the script only creates and
# replaces directories that are empty or missing, and never deletes a directory
# that already had files in it.
#
# Shared pins and helpers live in scripts/lib.sh.
# On other hosts or platforms use .github/workflows/build.yml instead.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CACHE="${GEODE_BUILD_DIR:-$ROOT/.build-cache}"
NDK_VERSION="${ANDROID_NDK_VERSION:-r29}"

# shellcheck source=lib.sh
. "$ROOT/scripts/lib.sh"

case "$(uname -s)-$(uname -m)" in
    Linux-x86_64 | Linux-amd64) ;;
    *)
        echo "error: this script builds on Linux x86_64 only." >&2
        echo "       use .github/workflows/build.yml to build on Windows, macOS or ARM." >&2
        exit 1
        ;;
esac

MOD_ID="$(json id)"
GEODE_VERSION="$(json geode)"
GEODE_VERSION="${GEODE_VERSION#v}"
GEODE_TAG="v$GEODE_VERSION"

GEODE_SDK_PATH="${GEODE_SDK_PATH:-$CACHE/sdk}"
GEODE_BINDINGS_PATH="${GEODE_BINDINGS_PATH:-$CACHE/bindings}"
ANDROID_NDK_ROOT="${ANDROID_NDK_ROOT:-$CACHE/ndk/android-ndk-$NDK_VERSION}"
GEODE_CLI="${GEODE_CLI:-$CACHE/cli/geode}"
BUILD_DIR="$CACHE/build-android64"

need git curl unzip python3 cmake ninja
mkdir -p "$CACHE"
rm -f "$CACHE"/download-*.zip

ensure_geode_sdk "$GEODE_SDK_PATH"
ensure_bindings "$GEODE_BINDINGS_PATH"
ensure_geode_cli "$GEODE_CLI"

if [ ! -x "$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++" ]; then
    say "Fetching the Android NDK $NDK_VERSION"
    fetch_zip "https://dl.google.com/android/repository/android-ndk-$NDK_VERSION-linux.zip" "$CACHE/ndk"
fi

# The SDK links every mod against the loader binary for its exact Geode version
# (bin/<major.minor.patch>/Geode.android64.so).
ensure_loader "$GEODE_SDK_PATH/bin/$GEODE_VERSION/Geode.android64.so" \
    "https://github.com/geode-sdk/geode/releases/download/$GEODE_TAG/geode-$GEODE_TAG-android64.zip" \
    "the Geode ($GEODE_VERSION) loader for Android64"

say "Configuring"
export GEODE_SDK="$GEODE_SDK_PATH"
export GEODE_BINDINGS_REPO_PATH="$GEODE_BINDINGS_PATH"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$CACHE/cpm}"
export PATH="$(dirname "$GEODE_CLI"):$PATH"
cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI=arm64-v8a \
    -DANDROID_PLATFORM=android-23 \
    -DANDROID_STL=c++_shared \
    -DCMAKE_BUILD_TYPE=Release \
    -DGEODE_DONT_INSTALL_MODS=On

say "Building"
cmake --build "$BUILD_DIR" --parallel "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

PACKAGE="$BUILD_DIR/$MOD_ID.geode"
[ -f "$PACKAGE" ] || { echo "error: the build did not produce $PACKAGE" >&2; exit 1; }

ARTIFACT="$MOD_ID-android64.geode"
mkdir -p "$ROOT/dist"
cp "$PACKAGE" "$ROOT/dist/$ARTIFACT"
(
    cd "$ROOT/dist"
    sha256sum "$ARTIFACT" > "$ARTIFACT.sha256"
)

# The relay is one file: ship it next to the packages so someone who only
# downloaded dist/ can still set up a server.
cp "$ROOT/server/server.js" "$ROOT/dist/live-editor-relay.js"

# Double-click launchers and a plain-text guide, so someone who only downloaded
# dist/ can set up a relay without reading a terminal command.
cp "$ROOT/server/start-relay-windows.bat" "$ROOT/dist/Start Relay (Windows).bat"
cp "$ROOT/server/relay-launcher.ps1" "$ROOT/dist/relay-launcher.ps1"
cp "$ROOT/server/start-relay-mac.command" "$ROOT/dist/Start Relay (Mac).command"
cp "$ROOT/server/start-relay-linux.sh" "$ROOT/dist/Start Relay (Linux).sh"
chmod +x "$ROOT/dist/Start Relay (Mac).command" "$ROOT/dist/Start Relay (Linux).sh"
cp "$ROOT/START-HERE.txt" "$ROOT/dist/START-HERE.txt"

# The relay serves this manifest, so every player's client updates itself from
# the same address it already uses.
python3 "$ROOT/scripts/make-updates.py"

say "Done"
ls -l "$ROOT/dist/$ARTIFACT" "$ROOT/dist/live-editor-relay.js"
cat "$ROOT/dist/$ARTIFACT.sha256"
echo
echo "Install: copy dist/$ARTIFACT into the game's geode/mods folder and restart."
echo "Windows, macOS and 32-bit Android: run .github/workflows/build.yml on GitHub."
