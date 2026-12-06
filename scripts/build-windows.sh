#!/usr/bin/env bash
# Builds dist/<mod id>-windows-x64.geode for Geode v6.1.0 / Geometry Dash 2.2091
# on Linux x86_64, without installing anything system-wide.
#
# Geode mods for Windows are normally built with Visual Studio. This is the
# cross toolchain Geode documents for Linux: clang-cl and lld-link from LLVM,
# Microsoft's Windows SDK and C++ CRT fetched with xwin, and the CMake toolchain
# file from geode-sdk/clang-msvc-sdk. Everything is cached in
# ${GEODE_BUILD_DIR:-<repo>/.build-cache} and reused on the next run; expect
# roughly 4 GB there, most of it the Windows SDK and CRT (the multi-gigabyte
# LLVM archive is deleted again after the few Windows-cross binaries have been
# unpacked).
#
# xwin downloads Microsoft's SDK under Microsoft's licence, so running this
# script accepts that licence for you (passed as --accept-license below).
#
# Needs: git, curl, unzip, tar with xz, python3, cmake, ninja. On Debian/Ubuntu:
#   sudo apt install git curl unzip tar xz-utils python3 cmake ninja-build
#
# Every downloaded tool can be overridden by pointing these at existing copies:
#   GEODE_SDK_PATH, GEODE_BINDINGS_PATH, GEODE_CLI, LLVM_ROOT, SPLAT_DIR,
#   MSVC_TOOLCHAIN
# A pre-set path is validated and then used as-is; the script only creates and
# replaces directories that are empty or missing, and never deletes a directory
# that already had files in it.
#
# Shared pins and helpers live in scripts/lib.sh.
# On other hosts or platforms use .github/workflows/build.yml instead.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CACHE="${GEODE_BUILD_DIR:-$ROOT/.build-cache}"

LLVM_VERSION="${LLVM_VERSION:-21.1.0}"
LLVM_MAJOR="${LLVM_VERSION%%.*}"
XWIN_VERSION="${XWIN_VERSION:-0.10.0}"
WINDOWS_SDK_VERSION="${WINDOWS_SDK_VERSION:-10.0.26100}"
WINDOWS_CRT_VERSION="${WINDOWS_CRT_VERSION:-14.44.17.14}"
# geode-sdk/clang-msvc-sdk has no releases, so pin the commit the toolchain was
# tested with.
CLANG_MSVC_SDK_COMMIT="6219a83c38f4a61b06b005ebe7fdc51c682ccdf1"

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
GEODE_CLI="${GEODE_CLI:-$CACHE/cli/geode}"
LLVM_ROOT="${LLVM_ROOT:-$CACHE/llvm-$LLVM_VERSION}"
SPLAT_DIR="${SPLAT_DIR:-$CACHE/splat}"
MSVC_TOOLCHAIN="${MSVC_TOOLCHAIN:-$CACHE/clang-msvc-sdk}"
BUILD_DIR="$CACHE/build-win64"

need git curl unzip tar python3 cmake ninja
mkdir -p "$CACHE"
rm -f "$CACHE"/download-*.zip "$CACHE"/download-*.tar.*

ensure_geode_sdk "$GEODE_SDK_PATH"
ensure_bindings "$GEODE_BINDINGS_PATH"
ensure_geode_cli "$GEODE_CLI"

# clang-cl, lld-link and the cross tools; only these are unpacked from the
# (multi-gigabyte) LLVM release, which is then deleted again.
llvm_ready() {
    [ -e "$LLVM_ROOT/bin/clang-cl" ] && [ -e "$LLVM_ROOT/bin/clang-$LLVM_MAJOR" ] \
        && [ -e "$LLVM_ROOT/bin/lld-link" ] && [ -e "$LLVM_ROOT/bin/llvm-lib" ] \
        && [ -e "$LLVM_ROOT/bin/llvm-nm" ] && [ -e "$LLVM_ROOT/bin/llvm-mt" ] \
        && [ -e "$LLVM_ROOT/bin/llvm-rc" ] \
        && ls "$LLVM_ROOT"/lib/clang/*/include/stdint.h >/dev/null 2>&1
}

if ! llvm_ready; then
    if [ -d "$LLVM_ROOT" ] && [ -n "$(ls -A "$LLVM_ROOT" 2>/dev/null)" ]; then
        echo "error: LLVM_ROOT ($LLVM_ROOT) is not a complete LLVM $LLVM_VERSION with" >&2
        echo "       clang-cl, lld-link and llvm-lib. Remove it or point LLVM_ROOT" >&2
        echo "       somewhere else; this script will not delete a directory it did not create." >&2
        exit 1
    fi
    say "Fetching LLVM $LLVM_VERSION and unpacking the Windows-cross tools"
    # Unpack next to the target and move it into place, so an interrupted
    # extraction never leaves a half-populated toolchain behind.
    rm -rf "$LLVM_ROOT.partial"
    mkdir -p "$LLVM_ROOT.partial"
    tarball="$CACHE/download-llvm-$LLVM_VERSION.tar.xz"
    curl -fL --retry 3 -o "$tarball" \
        "https://github.com/llvm/llvm-project/releases/download/llvmorg-$LLVM_VERSION/LLVM-$LLVM_VERSION-Linux-X64.tar.xz"
    tar -xJf "$tarball" -C "$LLVM_ROOT.partial" --strip-components=1 --wildcards \
        '*/bin/clang' '*/bin/clang++' '*/bin/clang-cl' "*/bin/clang-$LLVM_MAJOR" \
        '*/bin/lld' '*/bin/lld-link' '*/bin/ld.lld' \
        '*/bin/llvm-ar' '*/bin/llvm-lib' '*/bin/llvm-nm' '*/bin/llvm-mt' '*/bin/llvm-rc' \
        '*/lib/clang/*'
    rm -f "$tarball"
    rm -rf "$LLVM_ROOT"
    mv "$LLVM_ROOT.partial" "$LLVM_ROOT"
fi

XWIN="$CACHE/xwin/xwin"
if [ ! -x "$XWIN" ]; then
    say "Fetching xwin $XWIN_VERSION"
    mkdir -p "$CACHE/xwin"
    tarball="$(mktemp "$CACHE/download-XXXXXX.tar.gz")"
    curl -fL --retry 3 -o "$tarball" \
        "https://github.com/Jake-Shadle/xwin/releases/download/$XWIN_VERSION/xwin-$XWIN_VERSION-x86_64-unknown-linux-musl.tar.gz"
    tar -xzf "$tarball" -C "$CACHE/xwin" --strip-components=1
    rm -f "$tarball"
    chmod +x "$XWIN"
fi

splat_ready() {
    [ -f "$SPLAT_DIR/crt/include/vector" ] && [ -f "$SPLAT_DIR/sdk/include/um/Windows.h" ] \
        && ls "$SPLAT_DIR"/crt/lib/*/msvcprt.lib >/dev/null 2>&1 \
        && ls "$SPLAT_DIR"/sdk/lib/um/*/kernel32.lib >/dev/null 2>&1
}

if ! splat_ready; then
    if [ -d "$SPLAT_DIR" ] && [ -n "$(ls -A "$SPLAT_DIR" 2>/dev/null)" ]; then
        echo "error: SPLAT_DIR ($SPLAT_DIR) is not a complete xwin splat." >&2
        echo "       Remove it or point SPLAT_DIR somewhere else; this script will not" >&2
        echo "       delete a directory it did not create." >&2
        exit 1
    fi
    say "Unpacking the Windows SDK $WINDOWS_SDK_VERSION and the MSVC CRT with xwin"
    echo "     xwin downloads Microsoft's SDK under Microsoft's licence, and that licence"
    echo "     is accepted for you by running this script."
    rm -rf "$SPLAT_DIR.partial"
    "$XWIN" --accept-license --cache-dir "$CACHE/xwin-cache" \
        --manifest-version 17 --arch x86_64 \
        --sdk-version "$WINDOWS_SDK_VERSION" --crt-version "$WINDOWS_CRT_VERSION" \
        splat --output "$SPLAT_DIR.partial"
    rm -rf "$SPLAT_DIR"
    mv "$SPLAT_DIR.partial" "$SPLAT_DIR"
fi

if [ ! -f "$MSVC_TOOLCHAIN/clang-cl-msvc.cmake" ]; then
    if [ -d "$MSVC_TOOLCHAIN" ] && [ -n "$(ls -A "$MSVC_TOOLCHAIN" 2>/dev/null)" ]; then
        echo "error: MSVC_TOOLCHAIN ($MSVC_TOOLCHAIN) has no clang-cl-msvc.cmake." >&2
        echo "       Remove it or point MSVC_TOOLCHAIN somewhere else." >&2
        exit 1
    fi
    say "Fetching geode-sdk/clang-msvc-sdk"
    rm -rf "$MSVC_TOOLCHAIN"
    git clone https://github.com/geode-sdk/clang-msvc-sdk "$MSVC_TOOLCHAIN"
    git -C "$MSVC_TOOLCHAIN" checkout --quiet "$CLANG_MSVC_SDK_COMMIT"
fi

# The SDK links every mod against the loader import library for its exact Geode
# version (bin/<major.minor.patch>/Geode.lib).
ensure_loader "$GEODE_SDK_PATH/bin/$GEODE_VERSION/Geode.lib" \
    "https://github.com/geode-sdk/geode/releases/download/$GEODE_TAG/geode-$GEODE_TAG-win.zip" \
    "the Geode ($GEODE_VERSION) loader for Windows"

say "Configuring"
export GEODE_SDK="$GEODE_SDK_PATH"
export GEODE_BINDINGS_REPO_PATH="$GEODE_BINDINGS_PATH"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-$CACHE/cpm}"
export PATH="$LLVM_ROOT/bin:$(dirname "$GEODE_CLI"):$PATH"
# The xwin splat only carries the release CRT, so the compiler check has to be
# done in Release, and the runtime library is pinned to the DLL one (/MD) the
# game itself uses.
cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$MSVC_TOOLCHAIN/clang-cl-msvc.cmake" \
    -DSPLAT_DIR="$SPLAT_DIR" \
    -DHOST_ARCH=x86_64 \
    -DLLVM_PATH="$LLVM_ROOT/bin" \
    -DLLVM_VER="$LLVM_MAJOR" \
    -DCLANG_VER="$LLVM_MAJOR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TRY_COMPILE_CONFIGURATION=Release \
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL \
    -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
    -DGEODE_DONT_INSTALL_MODS=On

say "Building"
cmake --build "$BUILD_DIR" --parallel "$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"

PACKAGE="$BUILD_DIR/$MOD_ID.geode"
[ -f "$PACKAGE" ] || { echo "error: the build did not produce $PACKAGE" >&2; exit 1; }

ARTIFACT="$MOD_ID-windows-x64.geode"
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
echo "Android 64-bit: run scripts/build-android.sh. macOS and 32-bit Android: run .github/workflows/build.yml on GitHub."
