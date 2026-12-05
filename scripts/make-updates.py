#!/usr/bin/env python3
"""Writes dist/updates.json from the packages that are in dist/.

The relay serves this file, and the packages it names, to every mod install, so
players update themselves from the same address they already connect to. Run it
after building: it only lists platforms whose package exists, so a Windows-only
build never advertises an Android file that is not there.

    python3 scripts/make-updates.py

Both build scripts call this, so dist/ is always consistent with what was just
built.
"""

import hashlib
import json
import pathlib
import sys
import zipfile

PLATFORMS = {
    "windows": "{id}-windows-x64.geode",
    "android64": "{id}-android64.geode",
}


def package_metadata(path: pathlib.Path) -> dict:
    """The mod.json inside a .geode, so a stale package can be detected."""
    with zipfile.ZipFile(path) as archive:
        return json.loads(archive.read("mod.json"))


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    dist = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else root / "dist"

    try:
        mod = json.loads((root / "mod.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        print(f"error: cannot read mod.json: {error}", file=sys.stderr)
        return 1

    version = str(mod.get("version", "")).lstrip("vV")
    files = {}
    for platform, pattern in PLATFORMS.items():
        path = dist / pattern.format(id=mod["id"])
        if not path.is_file():
            continue

        # Never advertise a package that is not this version: a half-finished
        # build would otherwise be installed by every player and then be
        # offered again on the next launch, forever.
        try:
            embedded = package_metadata(path)
        except (OSError, ValueError, KeyError, zipfile.BadZipFile) as error:
            print(f"warning: {path.name} is not a readable package ({error}); not listed", file=sys.stderr)
            continue

        embedded_version = str(embedded.get("version", "")).lstrip("vV")
        if embedded.get("id") != mod["id"] or embedded_version != version:
            print(
                f"warning: {path.name} holds {embedded.get('id')} v{embedded_version}, "
                f"not {mod['id']} v{version}; not listed",
                file=sys.stderr,
            )
            continue

        data = path.read_bytes()
        files[platform] = {
            "url": f"/download/{path.name}",
            "sha256": hashlib.sha256(data).hexdigest(),
            "size": len(data),
        }

    document = {
        "latest": version,
        "notes": str(mod.get("description", "")),
        "files": files,
    }

    dist.mkdir(parents=True, exist_ok=True)
    target = dist / "updates.json"
    target.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")

    listed = ", ".join(files) if files else "no packages"
    try:
        shown = target.relative_to(root)
    except ValueError:
        shown = target
    print(f"wrote {shown} (v{version}, {listed})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
