"""Host-only model of the Door export recovery contract; never opens a device."""
import errno
import hashlib
import struct
import threading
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


def publish_model(backend, session, payload):
    """Hold the writer gate through reading, selecting and both syncs."""
    if not backend.writer_lock.acquire(blocking=False):
        raise OSError(errno.EBUSY, "history writer already active")
    try:
        publish_locked(backend, session, payload)
    finally:
        backend.writer_lock.release()


def publish_locked(backend, session, payload):
    observed = []
    for index in range(2):
        try:
            observed.append(backend.read(index))
        except OSError as error:
            observed.append(error)

    def read(index):
        value = observed[index]
        if isinstance(value, OSError):
            raise value
        return value

    recovery = probe(read)
    generation = next_generation(recovery)
    active = next((index for index, slot in enumerate(observed)
                   if recovery[1] is not None and decode(slot) == recovery[1]), None)
    inactive = 0 if active is None else 1 - active
    data, marker = encode(generation, session, payload)
    backend.stage(inactive, 0, data)
    backend.sync()
    backend.stage(inactive, 1, marker)
    backend.sync()


class RamSlots:
    """Fixture only; stage and durable buffers never open a file or device."""
    def __init__(self, slots, *, full_at=None, capacity=None, sync_error=None):
        self.slots = list(slots)
        self.pending = None
        self.full_at = full_at
        self.capacity = capacity
        self.sync_error = sync_error
        self.calls = []
        self.writer_lock = threading.Lock()

    def read(self, index):
        value = self.slots[index]
        if isinstance(value, OSError):
            raise value
        return value

    def stage(self, index, component, value):
        self.calls.append(("stage", index, component))
        if self.full_at == component and len(value) > self.capacity:
            # A short write may have become visible despite the ENOSPC.
            self.pending = (index, component, value[:self.capacity])
            self.flush_pending()
            raise OSError(errno.ENOSPC, "simulated capacity exhausted")
        self.pending = (index, component, value)

    def flush_pending(self):
        index, component, value = self.pending
        slot = list(self.slots[index])
        slot[component] = value
        self.slots[index] = tuple(slot)
        self.pending = None

    def sync(self):
        index, component, _ = self.pending
        self.calls.append(("sync", index, component))
        if self.sync_error == (component, "before"):
            raise OSError(errno.EIO, "simulated sync failure before durability")
        self.flush_pending()
        if self.sync_error == (component, "after"):
            raise OSError(errno.EIO, "simulated sync failure after durability")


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


    def test_quota_short_write_never_replaces_last_confirmed_snapshot(self):
        for active in range(2):
            for part in range(2):
                for capacity in (0, 1, len(self.new[part]) - 1):
                    slots = (self.old, self.stale) if active == 0 else (self.stale, self.old)
                    fixture = RamSlots(slots, full_at=part, capacity=capacity)
                    with self.assertRaises(OSError) as caught:
                        publish_model(fixture, b"B" * 16, bytes(range(256)) * 4)
                    self.assertEqual(caught.exception.errno, errno.ENOSPC)
                    self.assertEqual(fixture.slots[active], self.old)
                    self.assertEqual(probe(fixture.slots.__getitem__), ("valid", decode(self.old)))
                    self.assertEqual(fixture.calls, [
                        ("stage", 1 - active, 0), ("sync", 1 - active, 0),
                        ("stage", 1 - active, 1), ("sync", 1 - active, 1),
                    ][:part * 2 + 1])

    def test_sync_fault_yields_only_last_known_or_complete_next_snapshot(self):
        for phase in (0, 1):
            for timing in ("before", "after"):
                fixture = RamSlots((self.stale, self.old), sync_error=(phase, timing))
                with self.assertRaises(OSError) as caught:
                    publish_model(fixture, b"B" * 16, bytes(range(256)) * 4)
                self.assertEqual(caught.exception.errno, errno.EIO)
                expected = self.new if (phase, timing) == (1, "after") else self.old
                self.assertEqual(fixture.slots[1], self.old)
                self.assertEqual(probe(fixture.slots.__getitem__), ("valid", decode(expected)))

    def test_exact_capacity_and_unreadable_gate(self):
        fixture = RamSlots((self.stale, self.old), full_at=1, capacity=MARKER.size)
        publish_model(fixture, b"B" * 16, bytes(range(256)) * 4)
        self.assertEqual(fixture.slots, [self.new, self.old])
        unreadable = RamSlots((OSError(errno.EIO, "simulated read error"), self.old))
        with self.assertRaises(ValueError):
            publish_model(unreadable, self.session, b"must not stage")
        self.assertEqual(unreadable.calls, [])


    def test_concurrent_or_reentrant_writer_is_rejected_before_read(self):
        for phase in ("read", "data", "marker", "final sync"):
            with self.subTest(phase=phase):
                case = self
                seen = []

                class Interleaving(RamSlots):
                    def compete(self):
                        if seen:
                            return
                        seen.append(True)
                        with case.assertRaises(OSError) as error:
                            publish_model(self, b"C" * 16, b"competing")
                        case.assertEqual(error.exception.errno, errno.EBUSY)

                    def read(self, index):
                        if phase == "read":
                            self.compete()
                        return super().read(index)

                    def stage(self, index, component, value):
                        if phase == ("data" if component == 0 else "marker"):
                            self.compete()
                        super().stage(index, component, value)

                    def sync(self):
                        if phase == "final sync" and self.pending[1] == 1:
                            self.compete()
                        super().sync()

                fixture = Interleaving((self.stale, self.old))
                publish_model(fixture, b"B" * 16, bytes(range(256)) * 4)
                self.assertEqual(seen, [True])
                self.assertEqual(fixture.calls, [
                    ("stage", 0, 0), ("sync", 0, 0),
                    ("stage", 0, 1), ("sync", 0, 1),
                ])
                self.assertEqual(fixture.slots, [self.new, self.old])
                publish_model(fixture, b"C" * 16, b"retried")
                self.assertEqual(probe(fixture.read),
                                 ("valid", (decode(self.new)[0] + 1, b"C" * 16, b"retried")))

    def test_writer_error_releases_gate_and_retry_rechecks_durable_generation(self):
        for timing in ("before", "after"):
            with self.subTest(timing=timing):
                fixture = RamSlots((self.stale, self.old), sync_error=(1, timing))
                with self.assertRaises(OSError) as error:
                    publish_model(fixture, b"B" * 16, bytes(range(256)) * 4)
                self.assertEqual(error.exception.errno, errno.EIO)
                before = self.old if timing == "before" else self.new
                fixture.sync_error = None
                publish_model(fixture, b"C" * 16, b"retried")
                self.assertEqual(probe(fixture.read),
                                 ("valid", (decode(before)[0] + 1, b"C" * 16, b"retried")))


if __name__ == "__main__":
    unittest.main()
