"""Wrap the independently built assembler fixtures in Door's test format."""
import argparse
import struct
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("payload", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--data", action="store_true")
args = parser.parse_args()
code = args.payload.read_bytes()
entry = 2
if args.data:
    data = struct.pack("<Q", 0x8877665544332211)
    header = struct.pack("<8sIIIII", b"DOORAPP2", len(code), entry, 0, len(data), 4096 - len(data))
else:
    data = b""
    header = struct.pack("<8sIII", b"DOORAPP1", len(code), entry, 0)
if not entry < len(code) or len(header) + len(code) + len(data) > 4096:
    raise SystemExit("invalid fixture size")
args.output.write_bytes(header + code + data)
