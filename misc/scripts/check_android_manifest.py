#!/usr/bin/env python3

"""
Checks that every class named in the manifest of an APK exists in its code.
Android looks these classes up at start. A wrong name compiles without a warning, and the app then crashes.

Usage: python misc/scripts/check_android_manifest.py bin/android_release.apk [more APKs]
"""

import re
import struct
import sys
import zipfile
from typing import List, Set, Tuple

ATTR_NAME = 0x01010003
ATTR_TARGET_ACTIVITY = 0x01010202
COMPONENTS = {"application", "activity", "activity-alias", "service", "receiver", "provider"}


def read_strings(data: bytes, chunk: int) -> List[str]:
    count, _styles, flags, start = struct.unpack_from("<4I", data, chunk + 8)
    strings: List[str] = []
    for i in range(count):
        pos = chunk + start + struct.unpack_from("<I", data, chunk + 28 + 4 * i)[0]
        if flags & 0x100:  # UTF-8: the length in characters, then the length in bytes.
            pos += 2 if data[pos] & 0x80 else 1
            size = data[pos]
            pos += 1
            if size & 0x80:
                size = (size & 0x7F) << 8 | data[pos]
                pos += 1
            strings.append(data[pos : pos + size].decode("utf-8", "replace"))
        else:
            size = struct.unpack_from("<H", data, pos)[0]
            pos += 2
            if size & 0x8000:
                size = (size & 0x7FFF) << 16 | struct.unpack_from("<H", data, pos)[0]
                pos += 2
            strings.append(data[pos : pos + 2 * size].decode("utf-16-le", "replace"))
    return strings


def manifest_classes(data: bytes) -> List[Tuple[str, str]]:
    """Returns (tag, class name) for every class that the binary manifest names."""
    strings: List[str] = []
    ids: Tuple[int, ...] = ()
    found: List[Tuple[str, str]] = []
    pos = 8
    while pos < len(data):
        kind, header, size = struct.unpack_from("<HHI", data, pos)
        if kind == 0x0001:
            strings = read_strings(data, pos)
        elif kind == 0x0180:
            ids = struct.unpack_from(f"<{(size - header) // 4}I", data, pos + header)
        elif kind == 0x0102:
            tag_id, attr_start, attr_size, attr_count = struct.unpack_from("<4xIHHH", data, pos + header)
            tag = strings[tag_id]
            # The name of an alias is free. The activity that it starts has to exist.
            wanted = ATTR_TARGET_ACTIVITY if tag == "activity-alias" else ATTR_NAME
            for i in range(attr_count if tag in COMPONENTS else 0):
                attr = pos + header + attr_start + i * attr_size
                name_id, raw = struct.unpack_from("<4xIi", data, attr)
                if name_id < len(ids) and ids[name_id] == wanted and raw >= 0:
                    found.append((tag, strings[raw]))
        pos += size
    return found


def dex_classes(data: bytes) -> Set[str]:
    """Returns the names of all classes that a dex file defines."""
    string_ids, type_ids, class_count, class_defs = (
        struct.unpack_from("<I", data, offset)[0] for offset in (0x3C, 0x44, 0x60, 0x64)
    )
    classes: Set[str] = set()
    for i in range(class_count):
        type_id = struct.unpack_from("<I", data, class_defs + 32 * i)[0]
        string_id = struct.unpack_from("<I", data, type_ids + 4 * type_id)[0]
        pos = struct.unpack_from("<I", data, string_ids + 4 * string_id)[0]
        while data[pos] & 0x80:
            pos += 1
        pos += 1
        classes.add(data[pos : data.index(0, pos)].decode("utf-8", "replace")[1:-1].replace("/", "."))
    return classes


def supports_16k_pages(data: bytes) -> bool:
    # Android arm64 and x86_64 use little-endian ELF64. The loader maps each
    # PT_LOAD segment directly, so a single misaligned segment breaks startup.
    if len(data) < 64 or data[:6] != b"\x7fELF\x02\x01":
        return False
    table = struct.unpack_from("<Q", data, 32)[0]
    size, count = struct.unpack_from("<HH", data, 54)
    if size < 56 or table + size * count > len(data):
        return False
    found = False
    for i in range(count):
        pos = table + size * i
        if struct.unpack_from("<I", data, pos)[0] != 1:
            continue
        found = True
        offset, address = struct.unpack_from("<QQ", data, pos + 8)
        alignment = struct.unpack_from("<Q", data, pos + 48)[0]
        if alignment < 16384 or alignment & (alignment - 1) or (address - offset) % 16384:
            return False
    return found


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    failed = False
    for path in sys.argv[1:]:
        with zipfile.ZipFile(path) as apk:
            named = manifest_classes(apk.read("AndroidManifest.xml"))
            defined: Set[str] = set()
            for entry in apk.namelist():
                if re.fullmatch(r"classes\d*\.dex", entry):
                    defined |= dex_classes(apk.read(entry))
                if re.fullmatch(r"lib/(arm64-v8a|x86_64)/[^/]+\.so", entry):
                    if not supports_16k_pages(apk.read(entry)):
                        print(f"{path}: {entry} cannot load on Android with 16 KB pages")
                        failed = True
        if not any(tag == "activity" for tag, _ in named) or not defined:
            print(f"{path}: found no activity or no code. Is this an app?")
            failed = True
            continue
        missing = [(tag, name) for tag, name in named if name not in defined]
        for tag, name in missing:
            print(f"{path}: the manifest names the class {name} in <{tag}>, but the code does not have it.")
        if missing:
            failed = True
        else:
            print(f"{path}: all {len(named)} classes named in the manifest exist.")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
