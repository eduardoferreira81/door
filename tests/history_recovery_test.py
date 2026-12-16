"""Host-only model of the Door export recovery contract; never opens a device."""
import hashlib
import struct
import unittest

HEADER = struct.Struct(">4sBQ16sH")
MARKER = struct.Struct(">4sQ32s")
MAX_SIZE = 1024
MAX_GEN = (1 << 64) - 1


def encode(generation, session, payload, version=1):
    if not 0 < generation <= MAX_GEN or len(session) != 16 or not any(session):
        raise ValueError("invalid generation or session")
    if not 0 < len(payload) <= MAX_SIZE:
        raise ValueError("invalid length")
    data = HEADER.pack(b"DHIS", version, generation, session, len(payload)) + payload
    return data, MARKER.pack(b"DCMT", generation, hashlib.sha256(data).digest())


def decode(slot):
    data, marker = slot
    if not HEADER.size < len(data) <= HEADER.size + MAX_SIZE or len(marker) != MARKER.size:
        return None
    magic, version, generation, session, count = HEADER.unpack_from(data)
    if magic != b"DHIS" or version != 1 or not generation or not any(session):
        return None
    if count != len(data) - HEADER.size:
        return None
    expect = MARKER.pack(b"DCMT", generation, hashlib.sha256(data).digest())
    if marker != expect:
        return None
    return generation, session, data[HEADER.size:]


def recover(*slots):
    candidates = [candidate for slot in slots if (candidate := decode(slot))]
    if not candidates:
        return "unavailable", None
    highest = max(row[0] for row in candidates)
    newest = {row for row in candidates if row[0] == highest}
    return ("valid", newest.pop()) if len(newest) == 1 else ("conflict", None)


def next_generation(recovery):
    status, record = recovery
    if status == "conflict" or (record and record[0] == MAX_GEN):
        raise ValueError("recovery required")
    return record[0] + 1 if record else 1


class RecoveryTest(unittest.TestCase):
    def setUp(self):
        self.session = b"A" * 16
        self.old = encode(7, self.session, b"previous snapshot")
        self.stale = encode(6, self.session, b"the prior inactive slot")
        self.new = encode(8, b"B" * 16, bytes(range(256)) * 4)

    def test_every_data_prefix_and_guarded_marker(self):
        data, marker = self.new
        for n in range(len(data) + 1):
            for durable in (data[:n], data[:n] + self.stale[0][n:]):
                self.assertEqual(recover(self.old, (durable, self.stale[1])),
                                 recover(self.old))
        for n in range(MARKER.size):
            for durable in (marker[:n], marker[:n] + self.stale[1][n:]):
                self.assertEqual(recover(self.old, (data, durable)), recover(self.old))
        self.assertEqual(recover(self.old, self.new), recover(self.new))
        # A backend could return an error before OR after its marker became durable.
        self.assertEqual({recover(self.old, slot)[1][0]
                          for slot in ((data, self.stale[1]), self.new)}, {7, 8})

    def test_bad_record_cannot_override_valid_slot(self):
        data, marker = self.new
        for offset in range(len(data)):
            bad = data[:offset] + bytes([data[offset] ^ 1]) + data[offset + 1:]
            self.assertEqual(recover((bad, marker), self.old), recover(self.old))
        self.assertEqual(recover(encode(20, self.session, b"unknown", version=2),
                                 (b"", b"")), ("unavailable", None))
        self.assertEqual(recover((data, self.old[1])), ("unavailable", None))

    def test_conflict_limit_and_boot_scope(self):
        self.assertEqual(recover(self.new, self.new), recover(self.new))
        self.assertEqual(recover(self.new, encode(8, self.session, b"other")),
                         ("conflict", None))
        with self.assertRaises(ValueError):
            next_generation(("conflict", None))
        with self.assertRaises(ValueError):
            next_generation(recover(encode(MAX_GEN, self.session, b"saturated")))
        with self.assertRaises(ValueError):
            encode(1, self.session, b"A" * (MAX_SIZE + 1))
        self.assertEqual(next_generation(recover(self.old)), 8)
        self.assertEqual(recover(self.new)[1][1], b"B" * 16)
        self.assertNotEqual(recover(self.new)[1][1], self.session)


if __name__ == "__main__":
    unittest.main()
