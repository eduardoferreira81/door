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


def probe(read_slot):
    """Read exactly two slots; retain only an explicitly incomplete result on I/O error.

    The test interface returns (data, marker) for a complete read. Only
    (b'', b'') means an explicitly empty slot; partial device reads are errors.
    """
    slots = []
    failed = False
    for index in range(2):
        try:
            slots.append(read_slot(index))
        except OSError:
            failed = True
    status, record = recover(*slots)
    if failed:
        return ("incomplete", record) if record else ("unreadable", None)
    if status == "unavailable":
        return ("empty" if slots == [(b"", b"")] * 2 else "invalid"), None
    return status, record


def next_generation(recovery):
    status, record = recovery
    if status not in ("empty", "valid") or (record and record[0] == MAX_GEN):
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


    def test_unreadable_slot_never_certifies_latest_or_permits_reuse(self):
        for pair in ((self.old, self.new), (self.new, self.old)):
            for missing in range(2):
                attempts = []

                def read(index):
                    attempts.append(index)
                    if index == missing:
                        raise OSError("simulated read error")
                    return pair[index]

                result = probe(read)
                self.assertEqual(attempts, [0, 1])
                self.assertEqual(result, ("incomplete", decode(pair[1 - missing])))
                with self.assertRaises(ValueError):
                    next_generation(result)
                # A fresh read can establish which snapshot actually is latest.
                self.assertEqual(probe(pair.__getitem__), ("valid", decode(self.new)))

    def test_empty_invalid_and_unreadable_are_not_interchangeable(self):
        empty = (b"", b"")
        broken = (self.new[0][:-1], self.new[1])
        for pair, expected in (((empty, empty), "empty"), ((empty, broken), "invalid")):
            self.assertEqual(probe(pair.__getitem__), (expected, None))
        self.assertEqual(next_generation(("empty", None)), 1)

        for other in (empty, broken, None):
            def read(index):
                if index == 0 or other is None:
                    raise OSError("simulated read error")
                return other

            self.assertEqual(probe(read), ("unreadable", None))
        for status in ("unavailable", "invalid", "unreadable"):
            with self.assertRaises(ValueError):
                next_generation((status, None))

    def test_readable_pair_with_conflicting_generations_still_blocks(self):
        pair = (self.new, encode(8, self.session, b"conflicting snapshot"))
        result = probe(pair.__getitem__)
        self.assertEqual(result, ("conflict", None))
        with self.assertRaises(ValueError):
            next_generation(result)


if __name__ == "__main__":
    unittest.main()
