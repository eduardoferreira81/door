#!/usr/bin/env python3
"""Bake existing approved assets into freestanding 24-bit and 32-bit rasters."""
import argparse
import json
from pathlib import Path

from PIL import Image


def build(out, desktop):
    root = Path("assets/branding")
    with Image.open(root / "boot/nexus-flow-preview.png") as source:
        if source.size != (1280, 720):
            raise ValueError("unexpected dimensions for the approved boot asset")
        boot = source.convert("RGB").tobytes()
    rasters = {"door_art_boot": boot}
    if desktop:
        with Image.open(root / "wallpapers/nexus-flow-fhd.jpg") as source:
            if source.size != (1920, 1080):
                raise ValueError("expected the approved Full HD wallpaper")
            rasters["door_art_wall"] = source.convert("RGB").tobytes()
        with Image.open(root / "logos/nexus-flow-gradient.png") as source:
            rgba = source.convert("RGBA")
            for name, width, height in (("icon32", 32, 32), ("icon25", 25, 25),
                                        ("hero", 152, 151)):
                # Fit the original silhouette, not the canvas, with straight alpha.
                icon = rgba.copy()
                icon.thumbnail((width, height), Image.Resampling.LANCZOS)
                canvas = Image.new("RGBA", (width, height))
                canvas.paste(icon, ((width - icon.width)//2, (height - icon.height)//2))
                rasters[f"door_art_{name}"] = canvas.tobytes()
    assembly = ['    .section .rdata,"dr"']
    for symbol, data in rasters.items():
        path = out / f"{symbol}.bin"
        path.write_bytes(data)
        assembly.extend(("    .p2align 4", f"    .globl {symbol}", f"{symbol}:",
                         f"    .incbin {json.dumps(path.as_posix())}"))
    (out / "runtime-artwork.S").write_text("\n".join(assembly) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("out", type=Path)
    parser.add_argument("--desktop", action="store_true")
    args = parser.parse_args()
    build(args.out, args.desktop)
