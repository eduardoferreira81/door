"""Wrap the independently built assembler fixtures in Door's test format."""
import struct
import sys
from pathlib import Path

if len(sys.argv) != 3:
    raise SystemExit("usage: wrap_test_app.py PAYLOAD OUTPUT")
data = Path(sys.argv[1]).read_bytes()
entry = 2
if not entry < len(data) <= 4096 - 20:
    raise SystemExit("invalid fixture size")
Path(sys.argv[2]).write_bytes(struct.pack("<8sIII", b"DOORAPP1", len(data), entry, 0) + data)
