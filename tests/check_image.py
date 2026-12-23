"""Verify the optional features in the minimal example's compiled application."""

import argparse
from pathlib import Path
import re
import zlib


def verify(image, features):
    data = image.read_bytes()
    if not data.startswith(b"\xe9") or data[80:112].rstrip(b"\0") != b"pandacore_minimal":
        raise ValueError(f"{image} is not a PandaCore minimal app image")
    for marker in (b"DNS response:", b"Log: %.*s", b"gzip bytes", b"PCB serial:"):
        if (marker in data) != features:
            raise ValueError(f"Unexpected feature selection in {image}: {marker!r}")

    web = Path(__file__).resolve().parents[1] / "examples/minimal/web"
    streams = []
    for match in re.finditer(rb"\x1f\x8b\x08", data):
        try:
            streams.append(zlib.decompress(data[match.start():], 31))
        except zlib.error:
            continue
    for name in (web / "assets.txt").read_text(encoding="utf-8").splitlines():
        if ((web / name).read_bytes() in streams) != features:
            raise ValueError(f"Unexpected or stale asset in {image}: {name}")
    print(f"{image}: {len(data)} bytes, features={features}, verified")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--features", action="store_true")
    parser.add_argument("images", type=Path, nargs="+")
    args = parser.parse_args()
    for image in args.images:
        verify(image, args.features)
