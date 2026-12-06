#!/bin/sh
# Builds the host download and publishes the GitHub release for the version in
# mod.json. One command after a version bump:
#
#     scripts/make-release.sh              # build + publish
#     scripts/make-release.sh --dry-run    # build and print the plan only
#
# What it does:
#   1. reads the version from mod.json (for example v1.4.2)
#   2. checks dist/ is self-consistent: updates.json matches that version and
#      every .sha256 matches the package beside it
#   3. builds build/Live-Editor-<version>-host-files.zip with the relay, the
#      launchers, updates.json, START-HERE.txt and both mod packages, so the
#      folder a host unzips is complete and auto-update works from it
#   4. creates the tag and the release on GitHub, with notes taken from
#      changelog.md, and uploads the zip plus the individual packages
#
# Requirements: git (with a pushed branch), curl, python3, zip, and GITHUB_TOKEN
# in the environment (fine-grained token with Contents: read and write on the
# repository below). Nothing is written into the repository except build/,
# which git ignores.

set -eu

OWNER="${RELEASE_OWNER:-uxp70}"
REPO="${RELEASE_REPO:-live-editor}"
API="https://api.github.com/repos/$OWNER/$REPO"
UPLOADS="https://uploads.github.com/repos/$OWNER/$REPO"
DRY_RUN=0
[ "${1:-}" = "--dry-run" ] && DRY_RUN=1

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

die() {
    echo "error: $*" >&2
    exit 1
}

need() {
    command -v "$1" >/dev/null 2>&1 || die "$1 is required but not installed"
}

need git
need curl
need python3
need zip

[ -f mod.json ] || die "run this from the project (mod.json not found)"
[ -d dist ] || die "dist/ is missing"

version=$(python3 -c 'import json;print(json.load(open("mod.json"))["version"])')
[ -n "$version" ] || die "mod.json has no version"
tag=$version
bare=${version#v}

manifest_latest=$(python3 -c 'import json;print(json.load(open("dist/updates.json"))["latest"])')
[ "$manifest_latest" = "$bare" ] ||
    die "dist/updates.json says $manifest_latest but mod.json says $bare - rebuild the packages first"

packages=""
for file in dist/*.geode; do
    [ -f "$file" ] || die "no packages in dist/ - build them first"
    base=$(basename "$file")
    sum_file="dist/$base.sha256"
    [ -f "$sum_file" ] || die "$sum_file is missing"
    want=$(cut -d' ' -f1 "$sum_file")
    have=$(sha256sum "$file" | cut -d' ' -f1 2>/dev/null || shasum -a 256 "$file" | cut -d' ' -f1)
    [ "$want" = "$have" ] || die "$base does not match $sum_file - rebuild the packages first"
    packages="$packages $base"
done
[ -n "$packages" ] || die "dist/ has no .geode files"

for name in START-HERE.txt live-editor-relay.js relay-launcher.ps1 updates.json \
    "Start Relay (Windows).bat" "Start Relay (Mac).command" "Start Relay (Linux).sh"; do
    [ -f "dist/$name" ] || die "dist/$name is missing - rebuild dist/ first"
done

mkdir -p build
zip_path="build/Live-Editor-$tag-host-files.zip"
rm -f "$zip_path"
# -j keeps the file names themselves (including the spaces in the launchers);
# the archive has to unpack flat into one folder for the relay to work.
zip -q -j "$zip_path" \
    "dist/START-HERE.txt" \
    "dist/live-editor-relay.js" \
    "dist/relay-launcher.ps1" \
    "dist/updates.json" \
    "dist/Start Relay (Windows).bat" \
    "dist/Start Relay (Mac).command" \
    "dist/Start Relay (Linux).sh" \
    dist/*.geode \
    dist/*.geode.sha256
echo "built $zip_path ($(wc -c <"$zip_path" | tr -d ' ') bytes)"

# Release notes: the changelog section for this version, then the fixed parts
# every release needs (installing, hosting, checksums).
notes="build/release-notes-$tag.md"
python3 - "$version" "$notes" "$zip_path" <<'PY'
import json, re, sys

version, notes_path, zip_name = sys.argv[1], sys.argv[2], sys.argv[3]
bare = version.lstrip("v")
changelog = open("changelog.md", encoding="utf-8").read()
section = ""
match = re.search(r"^#\s+" + re.escape(version) + r"\s*$(.*?)(?=^#\s|\Z)", changelog, re.S | re.M)
if match:
    section = match.group(1).strip()

manifest = json.load(open("dist/updates.json", encoding="utf-8"))
sums = {}
for key, entry in manifest.get("files", {}).items():
    sums[entry["url"].rsplit("/", 1)[-1]] = entry["sha256"]

checksum_rows = "\n".join(
    f"| `{name}` | `{digest}` |" for name, digest in sorted(sums.items())
)

body = f"""# Live Editor {version}

Build levels together in real time. Everything for the Windows and Android builds is attached, plus the relay and launchers that host a session.

## Install the mod

**Windows** — `buffy.live-editor-windows-x64.geode`
1. Copy it into the game folder's `geode/mods/` (usually `C:\\Program Files\\Geometry Dash\\geode\\mods\\`).
2. Restart Geometry Dash. Needs Geode 6.1.0+ on Geometry Dash 2.2091.

**Android** — `buffy.live-editor-android64.geode`
1. With a file manager, copy it into
   `/storage/emulated/0/Android/media/com.geode.launcher/game/geode/mods/`
2. Restart Geometry Dash.
   Do **not** use Geode's "Install from file" on a copy that is still in `Download/`: Android can block Geode from reading it, and the game then reports "not a valid Geode mod". Geode 6.1.0+ required.

Check any download against its `.sha256` file (`sha256sum`, or `certutil -hashfile <file> SHA256` on Windows).

## Host the relay (one person)

Download **`{zip_name.rsplit("/", 1)[-1]}`** and unzip it into one folder. It contains the relay, the launchers, `updates.json`, `START-HERE.txt` and both mod builds - keep them together, because the relay serves the update manifest and packages from its own folder.

1. Install **Node.js 18+** once from <https://nodejs.org> (host only).
2. Double-click **Start Relay (Windows).bat** · **Start Relay (Mac).command** · `sh "Start Relay (Linux).sh"`.
3. No terminal stays open: the **relay panel** opens in your browser with the address to share, the live rooms, and **Stop the relay**.

## Friends not on your Wi-Fi

Press **Open to the internet** on the relay panel. It starts a free Cloudflare tunnel and shows the `https://` address to share; everyone (host included) pastes that into **LIVE -> Server setup -> Paste**. Install `cloudflared` once and the button appears (`winget install Cloudflare.cloudflared`, `brew install cloudflared`, or the download page). The address changes each time the tunnel restarts; for a fixed one, start the relay with `PUBLIC_URL` set to your domain.

## What's new in {version}

{section or "- No changelog entry for this version."}

## Checksums

| File | SHA-256 |
| --- | --- |
{checksum_rows}

Full documentation: [`README.md`](https://github.com/uxp70/live-editor#readme) · [`START-HERE.txt`](https://github.com/uxp70/live-editor/blob/main/START-HERE.txt)
"""

open(notes_path, "w", encoding="utf-8").write(body)
print(f"wrote {notes_path}")
PY

if [ "$DRY_RUN" = "1" ]; then
    echo
    echo "dry run: would publish release $tag on $OWNER/$REPO with:"
    unzip -l "$zip_path" | sed -n '4,$p' | sed 's/^/  /'
    echo "  + individual packages and their .sha256 files"
    echo "  notes: $notes"
    exit 0
fi

[ -n "${GITHUB_TOKEN:-}" ] || die "GITHUB_TOKEN is not set (fine-grained token with Contents: read and write)"
auth="Authorization: Bearer $GITHUB_TOKEN"

head_sha=$(git rev-parse HEAD)
if [ -n "$(git status --porcelain)" ]; then
    echo "warning: the working tree has uncommitted changes; the release will point at $head_sha" >&2
fi

existing=$(curl -sS -o /dev/null -w '%{http_code}' -H "$auth" "$API/releases/tags/$tag")
[ "$existing" = "404" ] || die "a release for $tag already exists - bump the version first"

payload=$(python3 - "$tag" "$head_sha" "$notes" <<'PY'
import json, sys
tag, sha, notes = sys.argv[1], sys.argv[2], sys.argv[3]
json.dump({
    "tag_name": tag,
    "target_commitish": sha,
    "name": f"Live Editor {tag}",
    "body": open(notes, encoding="utf-8").read(),
    "draft": False,
    "prerelease": False,
    "make_latest": "true",
}, sys.stdout)
PY
)
release=$(printf '%s' "$payload" | curl -sS -X POST -H "$auth" -H "Accept: application/vnd.github+json" \
    --data-binary @- "$API/releases")
release_id=$(printf '%s' "$release" | python3 -c 'import json,sys;print(json.load(sys.stdin).get("id",""))')
[ -n "$release_id" ] || die "could not create the release: $(printf '%s' "$release" | head -c 300)"
echo "created release $tag (id $release_id)"

upload() {
    path=$1
    name=$(basename "$path")
    encoded=$(python3 -c 'import sys,urllib.parse;print(urllib.parse.quote(sys.argv[1]))' "$name")
    code=$(curl -sS -o /tmp/release-upload.json -w '%{http_code}' -X POST -H "$auth" \
        -H "Content-Type: application/octet-stream" --data-binary @"$path" \
        "$UPLOADS/releases/$release_id/assets?name=$encoded")
    [ "$code" = "201" ] || die "upload of $name failed (HTTP $code): $(head -c 200 /tmp/release-upload.json)"
    echo "  uploaded $name"
}

upload "$zip_path"
for file in dist/*.geode dist/*.geode.sha256; do
    upload "$file"
done

echo
echo "published: https://github.com/$OWNER/$REPO/releases/tag/$tag"
