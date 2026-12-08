"""Build the deterministic, flat Door boot archive and emit a C include."""
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parent.parent
files = sorted((ROOT / "image").glob("*.txt"))
if not 1 <= len(files) <= 16:
    raise ValueError("boot archive needs 1 to 16 files")
archive = bytearray(b"DOORFS1\0" + struct.pack("<I", len(files)))
for path in files:
    name = path.name.encode("ascii")
    if not re.fullmatch(rb"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,30}", name):
        raise ValueError(f"invalid flat filename: {path.name}")
    content = path.read_bytes()
    if len(content) > 8192:
        raise ValueError(f"boot file exceeds 8192 bytes: {path.name}")
    archive.extend(struct.pack("<HI", len(name), len(content)) + name + content)
target = Path(sys.argv[1])
with target.open("w", encoding="ascii") as header:
    header.write("static const unsigned char initramfs_bytes[] = {\n")
    for index in range(0, len(archive), 16):
        header.write("    " + ", ".join(str(n) for n in archive[index:index + 16]) + ",\n")
    header.write("};\n")
