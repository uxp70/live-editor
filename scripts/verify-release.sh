#!/bin/sh
# Proves the release in this tree agrees with itself before anything is
# published. Every check below is something that has silently drifted before:
# a version bumped in mod.json but not in the changelog, a package in dist/
# that is not the one the manifest describes, a manifest hash from an older
# build, or a README byte count left behind by the previous release.
#
#     sh scripts/verify-release.sh                    # offline, strict
#     sh scripts/verify-release.sh --allow-unreleased  # CI while a bump is in flight
#     sh scripts/verify-release.sh --published         # also check the GitHub assets
#
# Exits 0 when everything agrees, 1 with the first disagreement otherwise.
# Nothing is written; the checks only read.
#
# --allow-unreleased is for the build workflow, not for publishing. Between a
# version bump and the moment dist/ is rebuilt from the CI artifact the tree
# cannot agree with itself, and that window is exactly when the artifact is
# needed. It keeps every check that protects the downloads (hashes, package
# contents, manifest sizes) and only reports the version agreement as a note.
# Publishing always uses the strict, no-flag form.

set -eu

PUBLISHED=0
ALLOW_UNRELEASED=0
for arg in "$@"; do
    case "$arg" in
        --published) PUBLISHED=1 ;;
        --allow-unreleased) ALLOW_UNRELEASED=1 ;;
        -h|--help)
            sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            echo "error: unknown argument: $arg (try --published)" >&2
            exit 2
            ;;
    esac
done

command -v python3 >/dev/null 2>&1 || {
    echo "error: python3 is required" >&2
    exit 2
}

root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"

[ -f mod.json ] || { echo "error: run this from the project (mod.json not found)" >&2; exit 2; }
[ -d dist ] || { echo "error: dist/ is missing" >&2; exit 2; }

PUBLISHED="$PUBLISHED" ALLOW_UNRELEASED="$ALLOW_UNRELEASED" python3 - <<'PY'
import glob
import hashlib
import json
import os
import re
import sys
import zipfile

failures = []
checks = 0
notes = []
unreleased = os.environ.get("ALLOW_UNRELEASED") == "1"


def pending(message):
    """A version disagreement that a rebuild is expected to clear."""
    if unreleased:
        notes.append("not released yet: " + message)
    else:
        fail(message)


def fail(message):
    failures.append(message)


def ok(label):
    global checks
    checks += 1
    print("  ok  " + label)


def bare(version):
    return str(version or "").strip().lstrip("vV")


def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def digest(path):
    hasher = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            hasher.update(chunk)
    return hasher.hexdigest()


print("verify-release: checking the tree agrees with itself")

# --- versions --------------------------------------------------------------
mod = json.loads(read("mod.json"))
version = mod.get("version", "")
if not version:
    fail("mod.json has no version field")
    print("verify-release: FAILED - mod.json has no version field")
    sys.exit(1)
wanted = bare(version)
ok("mod.json version is " + version)

changelog = read("changelog.md")
headings = re.findall(r"^#\s+(v?\d+(?:\.\d+)*)\s*$", changelog, re.M)
if not headings:
    fail("changelog.md has no '# vX.Y.Z' heading")
else:
    newest = headings[0]
    if bare(newest) != wanted:
        pending(
            "changelog.md's newest heading is %s but mod.json says %s - add the %s entry (or move it to the top)"
            % (newest, version, version)
        )
    else:
        ok("changelog.md's newest heading is " + newest)
    for older in headings[1:]:
        if bare(older) == wanted:
            fail("changelog.md has a second, older entry for %s" % version)
            break

# --- manifest --------------------------------------------------------------
manifest_path = "dist/updates.json"
if not os.path.isfile(manifest_path):
    fail("dist/updates.json is missing")
    manifest = {"files": {}, "latest": ""}
else:
    manifest = json.loads(read(manifest_path))
    latest = manifest.get("latest", "")
    if bare(latest) != wanted:
        pending(
            "dist/updates.json says latest %s but mod.json says %s - rebuild the packages (scripts/make-updates.py)"
            % (latest, version)
        )
    else:
        ok("dist/updates.json latest is " + str(latest))

# --- packages --------------------------------------------------------------
packages = sorted(glob.glob("dist/*.geode"))
if not packages:
    fail("dist/ has no .geode files")

by_name = {}
for path in packages:
    name = os.path.basename(path)
    by_name[name] = path
    sum_path = path + ".sha256"
    if not os.path.isfile(sum_path):
        fail("%s has no %s" % (name, os.path.basename(sum_path)))
        continue
    want = read(sum_path).split()[0].strip().lower() if read(sum_path).split() else ""
    have = digest(path)
    if not want:
        fail("%s is empty" % os.path.basename(sum_path))
    elif want != have:
        fail("%s does not match %s (file %s, sidecar %s)" % (name, os.path.basename(sum_path), have, want))
    else:
        ok("%s matches its .sha256" % name)

    # The member's own metadata has to be the version being released, or Geode
    # installs a package that reports an older version and re-updates forever.
    try:
        with zipfile.ZipFile(path) as archive:
            names = archive.namelist()
            if "mod.json" not in names:
                fail("%s has no mod.json member" % name)
            else:
                inner = json.loads(archive.read("mod.json").decode("utf-8"))
                inner_version = inner.get("version", "")
                if bare(inner_version) != wanted:
                    pending(
                        "%s inside %s says %s but the root mod.json says %s - the package was built before the bump"
                        % ("mod.json", name, inner_version, version)
                    )
                else:
                    ok("%s carries %s" % (name, inner_version))
            missing = [m for m in ("about.md", "changelog.md", "logo.png") if m not in names]
            if missing:
                fail("%s is missing %s" % (name, ", ".join(missing)))
    except (zipfile.BadZipFile, OSError, ValueError) as error:
        fail("%s is not a readable .geode archive (%s)" % (name, error))

# --- manifest entries point at the real files ------------------------------
files = manifest.get("files") or {}
if not files:
    fail("dist/updates.json has no files entries")
for key, entry in sorted(files.items()):
    url = str(entry.get("url", ""))
    name = url.rsplit("/", 1)[-1]
    if not name:
        fail("dist/updates.json entry %s has no url" % key)
        continue
    path = by_name.get(name)
    if not path:
        fail("dist/updates.json offers %s for %s but dist/ has no such package" % (name, key))
        continue
    size = os.path.getsize(path)
    if int(entry.get("size", -1)) != size:
        fail(
            "dist/updates.json says %s is %s bytes but the file is %d - rebuild the packages"
            % (name, entry.get("size"), size)
        )
    elif str(entry.get("sha256", "")).strip().lower() != digest(path):
        fail("dist/updates.json's sha256 for %s does not match the file - rebuild the packages" % name)
    else:
        ok("dist/updates.json describes %s (%d bytes)" % (name, size))

# --- the byte counts the README promises ----------------------------------
# The README promises a byte count for the Android package in the
# troubleshooting table ("must be exactly 420,609 bytes") and may name the file
# in the same line. Match either, by platform, so a line that only says
# "the current Android file" still counts.
readme = read("README.md")
platforms = [
    ("android", "android"),
    ("windows", "windows"),
    ("macos", "mac"),
    ("ios", "ios"),
]
for name in sorted(by_name):
    size = os.path.getsize(by_name[name])
    keyword = next((word for word, _ in platforms if word in name.lower()), None)
    sections = [name]
    if keyword:
        sections.append(keyword)

    checked = False
    for line in readme.splitlines():
        if keyword and keyword not in line.lower():
            continue
        if not keyword and name not in line:
            continue
        match = re.search(r"([0-9][0-9,]*)\s*bytes", line)
        if not match:
            continue
        stated = int(match.group(1).replace(",", ""))
        if stated != size:
            fail("README.md says %s is %s bytes but the file is %d - update the README" % (name, match.group(1), size))
        else:
            ok("README.md's byte count for %s is right" % name)
        checked = True
        break
    if not checked:
        notes.append("README.md states no byte count for " + name)

# --- the published release ------------------------------------------------
if os.environ.get("PUBLISHED") == "1":
    import urllib.error
    import urllib.request

    token = os.environ.get("GITHUB_TOKEN", "")
    request = urllib.request.Request(
        "https://api.github.com/repos/uxp70/live-editor/releases/latest",
        headers={"Accept": "application/vnd.github+json", "User-Agent": "live-editor-verify"},
    )
    if token:
        request.add_header("Authorization", "Bearer " + token)
    try:
        with urllib.request.urlopen(request, timeout=30) as response:
            release = json.loads(response.read().decode("utf-8"))
    except (urllib.error.URLError, OSError, ValueError) as error:
        fail("could not read the latest release from GitHub (%s)" % error)
        release = None

    if release is not None:
        tag = release.get("tag_name", "")
        if bare(tag) != wanted:
            fail("the latest GitHub release is %s but this tree is %s - publish it first" % (tag, version))
        else:
            ok("the latest GitHub release is " + tag)
        assets = {a.get("name"): a for a in release.get("assets", [])}
        for name, path in sorted(by_name.items()):
            asset = assets.get(name)
            if not asset:
                fail("the %s release has no %s asset" % (tag, name))
                continue
            published_digest = str(asset.get("digest") or "")
            local_digest = digest(path)
            if published_digest.startswith("sha256:"):
                if published_digest.split(":", 1)[1].lower() != local_digest:
                    fail("%s on GitHub is not the %s in dist/ - republish the asset" % (name, name))
                else:
                    ok("%s matches the published asset" % name)
            elif not published_digest:
                notes.append("GitHub reports no digest for %s; compared nothing" % name)
            else:
                notes.append("GitHub's digest for %s is %s, not sha256" % (name, published_digest))

# --- report ---------------------------------------------------------------
for note in notes:
    print("  --  " + note)

if failures:
    print("")
    for failure in failures:
        print("FAIL: " + failure)
    print("")
    print("verify-release: %d problem(s), %d check(s) passed" % (len(failures), checks))
    sys.exit(1)

print("verify-release: %d check(s) passed" % checks)
PY
