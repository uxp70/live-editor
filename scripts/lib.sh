#!/usr/bin/env bash
# Shared by build-android.sh and build-windows.sh. Sourced, not run on its own.
#
# Each script sets ROOT, CACHE, MOD_ID, GEODE_VERSION and GEODE_TAG before
# calling these, and keeps its own platform-specific steps. Everything the two
# Geode builds share and pin lives here, so the versions behind dist/ have one
# source of truth.

# Geode CLI used to package the mod.
CLI_VERSION="${GEODE_CLI_VERSION:-4.0.2}"
GEODE_CLI_MINIMUM="4.0.1"

# The bindings are generated from the game binaries, so a newer commit can
# change the generated API. This is the commit dist/ was built with.
GEODE_BINDINGS_COMMIT="87e339e570d4ff1fdb03387890d43921f52d549b"

say() { printf '\n== %s\n' "$*"; }

need() {
    for tool in "$@"; do
        command -v "$tool" >/dev/null 2>&1 || {
            echo "error: '$tool' is required but not installed" >&2
            exit 1
        }
    done
}

json() {
    python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])' "$ROOT/mod.json" "$1"
}

fetch_zip() { # url destination
    local url="$1" dest="$2" tmp
    mkdir -p "$dest"
    tmp="$(mktemp "$CACHE/download-XXXXXX.zip")"
    curl -fL --retry 3 -o "$tmp" "$url"
    unzip -oq "$tmp" -d "$dest"
    rm -f "$tmp"
}

ensure_geode_cli() { # path
    local cli="$1" found
    if [ ! -x "$cli" ]; then
        say "Fetching the Geode CLI v$CLI_VERSION"
        fetch_zip "https://github.com/geode-sdk/cli/releases/download/v$CLI_VERSION/geode-cli-v$CLI_VERSION-linux.zip" \
            "$(dirname "$cli")"
    fi
    chmod +x "$cli"
    found="$("$cli" --version | awk '{print $2}')"
    if [ "$(printf '%s\n%s\n' "$GEODE_CLI_MINIMUM" "$found" | sort -V | head -1)" != "$GEODE_CLI_MINIMUM" ]; then
        echo "error: Geode CLI $found is too old, $GEODE_CLI_MINIMUM or newer is required" >&2
        exit 1
    fi
}

ensure_geode_sdk() { # path
    local sdk="$1"
    # A pre-set path is used as-is; only an empty or missing directory is
    # populated, so nothing the script did not create is ever deleted.
    if [ -f "$sdk/CMakeLists.txt" ] && [ -d "$sdk/loader" ]; then
        return 0
    fi
    if [ -d "$sdk" ] && [ -n "$(ls -A "$sdk" 2>/dev/null)" ]; then
        echo "error: GEODE_SDK_PATH ($sdk) is not a Geode SDK checkout." >&2
        echo "       Point it at one, or remove the directory." >&2
        exit 1
    fi
    say "Fetching the Geode SDK $GEODE_TAG"
    rm -rf "$sdk"
    git clone --depth 1 --branch "$GEODE_TAG" https://github.com/geode-sdk/geode.git "$sdk"
}

ensure_bindings() { # path
    local path="$1"
    if [ ! -d "$path/.git" ]; then
        say "Fetching the Geode bindings at $GEODE_BINDINGS_COMMIT"
        mkdir -p "$path"
        git -C "$path" init -q
        git -C "$path" remote add origin https://github.com/geode-sdk/bindings.git 2>/dev/null \
            || git -C "$path" remote set-url origin https://github.com/geode-sdk/bindings.git
        git -C "$path" fetch --depth 1 origin "$GEODE_BINDINGS_COMMIT"
        git -C "$path" checkout -q --force FETCH_HEAD
    elif [ "$(git -C "$path" rev-parse HEAD 2>/dev/null || echo none)" != "$GEODE_BINDINGS_COMMIT" ]; then
        say "Switching the Geode bindings to $GEODE_BINDINGS_COMMIT"
        git -C "$path" fetch --depth 1 origin "$GEODE_BINDINGS_COMMIT"
        git -C "$path" checkout -q --force FETCH_HEAD
    fi
}

ensure_loader() { # path, url, label
    local loader="$1" url="$2" label="$3"
    [ -f "$loader" ] && return 0
    say "Fetching $label"
    fetch_zip "$url" "$(dirname "$loader")"
}
