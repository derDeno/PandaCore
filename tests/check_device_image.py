"""Verify the device example includes all web assets and fits both OTA slots."""

import argparse
from pathlib import Path
import re
import struct
import zlib


def verify(image):
    app = image.read_bytes()
    if not app.startswith(b"\xe9") or app[80:112].rstrip(b"\0") != b"pandacore_device":
        raise ValueError(f"{image} is not the PandaCore device application")

    # Native IDF and PlatformIO use different names for the partition artifact.
    table = image.parent / "partitions.bin"
    if not table.exists():
        table = image.parent / "partition_table" / "partition-table.bin"
    partitions = table.read_bytes()
    slots = {}
    for fields in struct.iter_unpack("<HBBLL16sL", partitions):
        magic, kind, subtype, _, length, _, _ = fields
        if magic != 0x50AA:
            break
        if kind == 0 and subtype in (0x10, 0x11):
            slots[subtype] = length
    if len(slots) != 2 or any(len(app) > size for size in slots.values()):
        raise ValueError(f"{image} exceeds the OTA layout")

    payloads = []
    for match in re.finditer(rb"\x1f\x8b\x08\x00\x00\x00\x00\x00", app):
        try:
            payloads.append(zlib.decompress(app[match.start():], 31))
        except zlib.error:
            continue
    root = Path(__file__).resolve().parents[1]
    manifest = root / "examples/device/web/assets.txt"
    for entry in manifest.read_text(encoding="utf-8").splitlines():
        file = root / "web" / entry[1:] if entry.startswith("@") else manifest.parent / entry
        if file.read_bytes() not in payloads:
            raise ValueError(f"Stale or missing asset {entry} in {image}")
    print(f"{image}: {len(app)} bytes, all assets present, both OTA slots fit")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("images", type=Path, nargs="+")
    for image in parser.parse_args().images:
        verify(image)
