"""Report whether a packaged .geode carries every binary the loader will ask for.

This mirrors what the Geode loader does at install time, because a mismatch here
is invisible everywhere else:

  * the binary name is not a guess, the loader builds it itself as
    "<mod id>" + GEODE_PLATFORM_EXTENSION, so on iOS it only ever asks for
    "<mod id>.ios.dylib". An archive without that exact entry is rejected with
    "Unable to find platform binary under the name ...";
  * every check compares the path component of a zip entry name, so
    "./afterflow.prsevend.ios.dylib" or "afterflow.prsevend.ios.dylib/" is just as
    missing as no entry at all;
  * the iOS loader has no zstd support. A zstd-compressed entry still shows up in
    the archive listing, but the loader cannot extract it, so the file never
    appears on disk and the game reports "No binary could be found for current
    platform". check-geode-compression.py covers that separately.

Usage:
    python tools/check-geode-manifest.py out
"""

import json
import sys
import zipfile
from pathlib import Path

EXTENSIONS = (
    "win",
    "mac",
    "android",
    "android32",
    "android64",
    "ios",
)

PLATFORM_EXTENSION = {
    "win": ".dll",
    "mac": ".dylib",
    "android": ".android32.so",  # "android" means both ABIs; 32 is the floor
    "android32": ".android32.so",
    "android64": ".android64.so",
    "ios": ".ios.dylib",
}


def entry_names(archive):
    """Zip entry names the way the loader compares them: path component only."""
    names = set()
    for info in archive.infolist():
        name = info.filename.replace("\\", "/")
        if name.endswith("/"):
            continue  # directory record
        names.add(name.rsplit("/", 1)[-1])
    return names


def check(path: Path) -> bool:
    ok = True
    try:
        with zipfile.ZipFile(path) as archive:
            names = entry_names(archive)
            try:
                metadata = json.loads(archive.read("mod.json").decode("utf-8-sig"))
            except (KeyError, ValueError) as error:
                print(f"{path}: BAD - mod.json unreadable ({error})")
                return False
    except zipfile.BadZipFile as error:
        print(f"{path}: BAD - not a zip archive ({error})")
        return False

    mod_id = metadata.get("id", "")
    if not mod_id:
        print(f"{path}: BAD - mod.json has no id")
        return False

    gd = metadata.get("gd", {})
    if isinstance(gd, str):
        gd = {platform: gd for platform in EXTENSIONS}
    wanted = list(gd.keys()) if gd else []
    if not wanted:
        print(f"{path}: BAD - mod.json declares no gd versions")
        return False

    for platform in wanted:
        extension = PLATFORM_EXTENSION.get(platform)
        if extension is None:
            print(f"{path}: BAD - unknown gd platform \"{platform}\"")
            ok = False
            continue
        binaries = [mod_id + extension]
        if platform == "android":
            binaries.append(mod_id + ".android64.so")
        missing = [binary for binary in binaries if binary not in names]
        if missing:
            print(f"{path}: BAD - {platform} needs \"{missing[0]}\" and the package has no such entry")
            ok = False
    if ok:
        binaries = ", ".join(wanted)
        print(f"{path}: ok - every declared platform has its binary ({binaries})")
    return ok


def main(argv):
    if len(argv) < 2:
        print("usage: check-geode-manifest.py <package-or-directory>")
        return 2
    targets = []
    for argument in argv[1:]:
        path = Path(argument)
        targets.extend(sorted(path.rglob("*.geode")) if path.is_dir() else [path])
    if not targets:
        print("no .geode files found")
        return 1
    results = [check(target) for target in targets if target.exists()]
    return 0 if all(results) else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
