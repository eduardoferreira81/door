"""Wrap independent Door lab programs, not firmware or Windows applications."""
import argparse
import struct
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("payload", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--entry", type=int, default=2)
group = parser.add_mutually_exclusive_group()
group.add_argument("--data", action="store_true", help="use the assembly data fixture")
group.add_argument("--data-file", type=Path)
args = parser.parse_args()
code = args.payload.read_bytes()
data = b""
if args.data:
    data = struct.pack("<Q", 0x8877665544332211)
elif args.data_file:
    data = args.data_file.read_bytes()
if not 0 <= args.entry < len(code) or len(code) > 4096 or len(data) > 4096:
    raise SystemExit("invalid code, entry or data size")
if args.data or args.data_file:
    header = struct.pack("<8sIIIII", b"DOORAPP2", len(code), args.entry, 0,
                         len(data), 4096 - len(data))
else:
    header = struct.pack("<8sIII", b"DOORAPP1", len(code), args.entry, 0)
if len(header) + len(code) + len(data) > 4096:
    raise SystemExit("program exceeds the Door lab file limit")
args.output.write_bytes(header + code + data)
