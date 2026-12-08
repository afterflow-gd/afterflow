"""Reject a packaged .geode whose slices name the wrong platform.

Geode picks the binary to load by name, not by content: on iOS the loader only
ever looks for "<mod id>.ios.dylib" and dies with "Unable to find platform binary
under the name ..." when the archive does not carry that exact entry. A package
can therefore look complete (all five slices present) while the iOS one is really
a macOS dylib that got renamed, which fails on device in a way nothing else in CI
can see.

This walks every packaged .geode and checks the Mach-O headers of the two Mach-O
slices: the macOS one must be a macOS binary and the iOS one must be an iOS one.

Usage:
    python tools/check-geode-slices.py out
"""

import struct
import sys
import zipfile
from pathlib import Path

IOS_SLICE = "afterflow.prsevend.ios.dylib"
MAC_SLICE = "afterflow.prsevend.dylib"

FAT_MAGIC = 0xBEBAFECA  # cafebabe, big endian on disk
MH_MAGIC_64 = 0xFEEDFACF
LC_BUILD_VERSION = 0x32
PLATFORM_MACOS = 1
PLATFORM_IOS = 2


def thin_slices(data):
    """Return the per-architecture slices of a thin or fat Mach-O."""
    if struct.unpack_from(">I", data, 0)[0] != FAT_MAGIC:
        return [data]
    count = struct.unpack_from(">I", data, 4)[0]
    slices = []
    for index in range(count):
        offset, size = struct.unpack_from(">II", data, 8 + index * 20)
        slices.append(data[offset:offset + size])
    return slices


def build_platform(slice_data):
    """Return the LC_BUILD_VERSION platform of a thin Mach-O, or None."""
    if len(slice_data) < 32 or struct.unpack_from("<I", slice_data, 0)[0] != MH_MAGIC_64:
        return None
    count = struct.unpack_from("<I", slice_data, 16)[0]
    offset = 32
    for _ in range(count):
        cmd, size = struct.unpack_from("<II", slice_data, offset)
        if cmd == LC_BUILD_VERSION:
            return struct.unpack_from("<I", slice_data, offset + 8)[0]
        offset += size
    return None


def check(path: Path) -> bool:
    try:
        with zipfile.ZipFile(path) as archive:
            names = archive.namelist()
            if IOS_SLICE not in names:
                return True  # already reported by check-geode-platforms.py
            platforms = [build_platform(s) for s in thin_slices(archive.read(IOS_SLICE))]
            mac = build_platform(archive.read(MAC_SLICE)) if MAC_SLICE in names else None
    except (zipfile.BadZipFile, struct.error) as error:
        print(f"{path}: BAD - unreadable package ({error})")
        return False
    if not platforms or any(platform != PLATFORM_IOS for platform in platforms):
        print(f"{path}: BAD - {IOS_SLICE} is not an iOS binary (platforms: {platforms})")
        return False
    if mac is not None and mac != PLATFORM_MACOS:
        print(f"{path}: BAD - {MAC_SLICE} is not a macOS binary (platform {mac})")
        return False
    print(f"{path}: ok - iOS slice is a real iOS binary")
    return True


def main(argv):
    if len(argv) < 2:
        print("usage: check-geode-slices.py <package-or-directory>")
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
