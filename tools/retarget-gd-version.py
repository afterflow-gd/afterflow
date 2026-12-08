"""Retarget mod.json at another Geometry Dash / Geode version.

Geode's CMake refuses to configure when mod.json disagrees with the installed
SDK, so testing one package against another SDK needs the two version fields
rewritten in a throwaway checkout. Afterflow ships gd 2.2091 on geode 6 only;
this is a local helper, and the CMake configure still refuses a geode 5 sdk.

Only the version fields are touched; the source and the settings still have to
be compatible with that SDK for the build to succeed.

usage: retarget-gd-version.py <gd-version> <geode-version> [mod.json]
"""

import json
import sys
from pathlib import Path


def main(argv):
    if len(argv) < 3:
        print("usage: retarget-gd-version.py <gd-version> <geode-version> [mod.json]")
        return 2

    gd_version, geode_version = argv[1], argv[2]
    path = Path(argv[3]) if len(argv) > 3 else Path("mod.json")
    if not path.is_file():
        print(f"{path}: not found")
        return 1

    data = json.loads(path.read_text(encoding="utf-8"))

    platforms = data.get("gd")
    if not isinstance(platforms, dict) or not platforms:
        print(f"{path}: no gd platforms to retarget")
        return 1

    previous_geode = data.get("geode")
    previous_gd = dict(platforms)

    data["geode"] = geode_version
    for platform in platforms:
        platforms[platform] = gd_version

    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"{path}: geode {previous_geode} -> {geode_version}")
    for platform in sorted(previous_gd):
        print(f"{path}: gd.{platform} {previous_gd[platform]} -> {gd_version}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
