"""The validator must reject mere persistence, fake motion and stale handoffs."""
import unittest

from overlap import validate
from transitions import scan_runs


class RejectedEvidence(unittest.TestCase):
    base = [
        ("linux_signal", 1), ("before_userspace_changes", 1), ("pid1_ns", 1000),
        ("first_page", 0), ("display_open_ns", 2000), ("overlap_open_changes", 2),
        ("overlap_open_blanks", 0), ("overlap_changes", 3), ("overlap_blanks", 0),
        ("overlap_first_tick", 3), ("overlap_kernel_seen_tick", 5),
        ("overlap_changed_tick", 6), ("overlap_release_tick", 9), ("overlap_hz", 62500000),
        ("overlap_method", 1), ("overlap_wait_ns", 15), ("overlap_request_ns", 3000),
        ("overlap_ack_ns", 3015), ("overlap_written_ns", 4000),
        ("overlap_active_ns", 4000), ("sample_ns", 2500), ("first_commit_ns", 5000),
        ("core_off_seen_ns", 6000), ("core_linux_mpidr", 1), ("core_linux_ns", 7000),
    ]

    def check(self, events, images=("a1", "flat", "a1"), mode="change"):
        serial = "".join(f"accel {name} {value}\r\n" for name, value in events)
        return validate(serial, "accelerometer", mode, images)

    def test_valid(self):
        self.assertEqual(self.check(self.base)["changes_at_release"], 3)

    def test_markers(self):
        for i in range(len(self.base)):
            with self.subTest(missing=self.base[i][0]), self.assertRaises((KeyError, RuntimeError)):
                self.check(self.base[:i] + self.base[i+1:])
        for i, (marker, _) in enumerate(self.base):
            with self.subTest(duplicate=marker), self.assertRaises(RuntimeError):
                self.check(self.base[:i] + [self.base[i]] + self.base[i:])

    def test_invalid_order(self):
        for name, value in [("linux_signal", 2), ("before_userspace_changes", 0),
                            ("overlap_open_changes", 4), ("overlap_blanks", 1),
                            ("overlap_changed_tick", 5), ("overlap_active_ns", 3900), ("overlap_method", 2), ("overlap_ack_ns", 2999),
                            ("overlap_wait_ns", 14), ("sample_ns", 3010),
                            ("first_commit_ns", 3999), ("overlap_release_tick", 1),
                            ("core_off_seen_ns", 3999), ("core_linux_mpidr", 0),
                            ("core_linux_ns", 6000)]:
            with self.subTest(name=name), self.assertRaises(RuntimeError):
                self.check([(k, value if k == name else v) for k, v in self.base])
        with self.assertRaises(RuntimeError):
            self.check([(k, v + 100_000_000 if k in ("overlap_written_ns", "overlap_active_ns", "first_commit_ns") else v)
                        for k, v in self.base])

    def test_reclaim(self):
        with self.assertRaises(RuntimeError):
            self.check(self.base + [("reclaim_failed", 7001)])
        with self.assertRaises(RuntimeError):
            self.check(self.base[:-3] + self.base[-3:][::-1])
        with self.assertRaises(RuntimeError):
            self.check(self.base[-3:] + self.base[:-3])

    def test_resample(self):
        self.assertEqual(self.check([("handoff_resample_ns", 2400)] + self.base)["resampled"], 1)
        for stamp in (0, 2500, 3000):
            with self.assertRaises(RuntimeError):
                self.check([("handoff_resample_ns", stamp)] + self.base)

    def test_parked(self):
        parked = self.base[:-3] + [("core_still_on_ns", 7000)]
        result = self.check(parked, mode="park")
        self.assertEqual((result["core_result"], result["worker_mpidr"]), ("still_powered", ""))
        with self.assertRaises(RuntimeError):
            self.check(parked)
        for invalid in [self.base, self.base[:-3], parked + self.base[-3:],
                        self.base[:-3] + [("core_still_on_ns", 4000)]]:
            with self.assertRaises(RuntimeError):
                self.check(invalid, mode="park")

    def test_during_copy(self):
        a, b = b"abcXYZzzzabc", b"ABCxyzZZZabc"
        self.assertEqual(scan_runs(b"ABCxyzzzzabc", a, b), 2)
        self.assertEqual(scan_runs(b"ABCXYZZZZabc", a, b), 3)
        self.assertEqual(scan_runs(b"Abcxyzzzzabc", a, b), 0)
        self.assertEqual(scan_runs(b"ABCxyzzzzabd", a, b), 0)
        with self.assertRaises(ValueError):
            scan_runs(a[:-1], a, b)

    def test_pictures(self):
        for sequence in [("a1", "a1"), ("a1", "flat", "expired", "a1"),
                         ("flat", "a1"), ("a1", "flat", "tilted")]:
            with self.subTest(sequence=sequence), self.assertRaises(RuntimeError):
                self.check(self.base, sequence)


if __name__ == "__main__":
    unittest.main()
