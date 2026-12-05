#!/usr/bin/env python3
"""Generate minimal valid PNG assets required by port/uwp-xb1/Package.appxmanifest."""

from pathlib import Path
import struct
import sys
import zlib


def make_solid_png(width: int, height: int, rgba: tuple[int, int, int, int]) -> bytes:
    def chunk(tag: bytes, payload: bytes) -> bytes:
        return (
            struct.pack(">I", len(payload))
            + tag
            + payload
            + struct.pack(">I", zlib.crc32(tag + payload) & 0xFFFFFFFF)
        )

    r, g, b, a = rgba
    row = b"\x00" + bytes([r, g, b, a]) * width
    raw = row * height
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(raw, level=9))
        + chunk(b"IEND", b"")
    )


def main() -> int:
    out_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("port/uwp-xb1/Assets")
    out_dir.mkdir(parents=True, exist_ok=True)
    assets = {
        "StoreLogo.png": (50, 50, (16, 48, 22, 255)),
        "Square44x44Logo.png": (44, 44, (16, 48, 22, 255)),
        "Square150x150Logo.png": (150, 150, (16, 48, 22, 255)),
        "SplashScreen.png": (620, 300, (16, 16, 16, 255)),
    }
    for name, (w, h, rgba) in assets.items():
        path = out_dir / name
        if not path.exists():
            path.write_bytes(make_solid_png(w, h, rgba))
            print(f"generated {path} ({w}x{h})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
