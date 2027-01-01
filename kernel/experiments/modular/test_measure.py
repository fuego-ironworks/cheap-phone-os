"""Exercise negative controls without claiming a virtual or physical boot."""
import unittest

from measure import validate


class Timing(unittest.TestCase):
    def setUp(self):
        self.data = dict(pid1_ns=1, first_page=2, overlap=1, delay_ms=210, worker_ns=4,
                         chat_ns=6, chat_pid=10, display_open_ns=7, chat_commit_ns=8,
                         load_ns=210000004, loaded_ns=210000005, input_ready_ns=210000007,
                         home_swipe_ns=210000008, home_ns=210000009, home_commit_ns=210000011)

    def trace(self, **extra):
        return "".join(f"accel {k} {v}\n" for k, v in (self.data | extra).items())

    def test_late_input(self):
        times = validate(self.trace(), "fastchat", 1, 210)
        self.assertEqual(times["guest_pid1_to_commit_ns"], 7)
        self.assertEqual(times["guest_pid1_to_frame_and_input_ns"], 210000006)

    def test_reject(self):
        for change in [dict(input_ready_ns=7), dict(load_ns=210000003), dict(overlap=0),
                       dict(module_errno=2), dict(home_swipe_ns=210000001),
                       dict(display_open_ns=9), dict(delay_ms=0), dict(loaded_ns=3)]:
            with self.subTest(change=change), self.assertRaises((ValueError, RuntimeError)):
                validate(self.trace(**change), "fastchat", 1, 210)
        with self.assertRaisesRegex(ValueError, "order"):
            validate(self.trace(overlap=0), "fastchat", 0, 210)

    def test_absent_module(self):
        for key in ("loaded_ns", "input_ready_ns", "home_swipe_ns", "home_ns", "home_commit_ns"):
            del self.data[key]
        validate(self.trace(module_errno=2), "fastchat", 1, 210, missing=True)
        for change in [dict(module_errno=1), dict(module_errno=2, input_ready_ns=210000010)]:
            with self.assertRaises(ValueError):
                validate(self.trace(**change), "fastchat", 1, 210, missing=True)


if __name__ == "__main__":
    unittest.main()
