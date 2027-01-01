"""Host regression tests. The separate QEMU job supplies the actual boots."""
from contextlib import redirect_stdout
import csv
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import boot_test as boot


def trace(*events):
    return "".join(f"accel {event}\n" for event in events)


class Controls(unittest.TestCase):
    def test_missing_device_never_presents(self):
        cases = {
            "no-sensor": trace("missing_sensor 2", "input_ready_ns 3", "waiting_for_sample_ns 4",
                               "home_commit_ns 5", "files_commit_ns 6"),
            "no-display": trace("missing_screen 2", "unshown_sample_ns 3", "files_ready_ns 4"),
        }
        for trial, serial in cases.items():
            self.assertTrue(boot.control_ready(serial, trial))
            self.assertFalse(boot.control_ready(serial.split("\n", 1)[1], trial))
            for event in ("sample_ns", "buffers_ns", "first_commit_ns", "expired_ns", "recovered_ns"):
                with self.subTest(trial=trial, event=event), self.assertRaisesRegex(RuntimeError, event):
                    boot.control_ready(serial + trace(event + " 7"), trial)
        for event in ("home_commit_ns", "files_commit_ns"):
            with self.assertRaisesRegex(RuntimeError, event):
                boot.control_ready(cases["no-display"] + trace(event + " 7"), "no-display")

    def test_selected_isolation(self):
        chat = trace("first_page 2", "chat_pid 2", "chat_commit_ns 4", "input_ready_ns 2")
        boot.validate_selected(chat, "fastchat")
        for extra in ("app_ns", "chat_pid", "files_ns", "missing_sensor"):
            with self.assertRaises(RuntimeError):
                boot.validate_selected(chat + trace(extra + " 8"), "fastchat")
        waiting = trace("first_page 1", "files_pid 2", "input_ready_ns 3",
                        "storage_wait_ns 5", "files_wait_commit_ns 6")
        boot.validate_selected(waiting, "no-storage")
        with self.assertRaises(RuntimeError):
            boot.validate_selected(waiting + trace("files_ready_ns 10"), "no-storage")

    def test_delayed_read_requires_wait_and_new_sample(self):
        serial = trace("app_ns 1", "first_read_ns 21", "waiting_for_sample_ns 1000000020",
                       "buffers_ns 20", "sample_ns 1500000021", "first_commit_ns 1500000030")
        boot.check_late_sensor(serial)
        for bad in (serial.replace("1500000021", "1300000000"),
                    serial.replace("first_read_ns 21", "first_read_ns 400000000"),
                    serial.replace("first_read_ns", "missing_clock_origin"),
                    serial.replace("waiting_for_sample_ns", "missing_sensor"),
                    trace("first_commit_ns 4") + serial):
            with self.assertRaisesRegex(RuntimeError, "late-sensor"):
                boot.check_late_sensor(bad)


def table(name):
    with Path(name).open(newline="") as source:
        return list(csv.DictReader(source, delimiter="\t"))


class Reports(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(work.name)
        self.enterContext(redirect_stdout(io.StringIO()))

    def test_even_fast_replays_leave_physical_error_unknown(self):
        with patch.object(boot, "boot", return_value=(30, 20, 10, 1, 2, 3, 10)):
            boot.run("kernel")
        timings = table("virtual-boot.tsv")
        attempts = table("boot-attempts.tsv")
        self.assertEqual([row["trial"] for row in timings], [str(i) for i in range(1, 11)])
        self.assertEqual(len(attempts), 17)
        self.assertEqual([row["first_program"] for row in attempts[-4:]],
                         ["fastchat", "material-files", "material-files", "material-files"])
        self.assertEqual([row["trial"] for row in attempts[10:13]],
                         ["no-sensor", "no-display", "late-sensor"])
        self.assertEqual(attempts[10]["sensor"], "absent")
        self.assertEqual(attempts[11]["display"], "absent")
        self.assertEqual(attempts[12]["sensor"], "a1-replay-after-1500ms")
        self.assertTrue(all(row["qemu_result"] == "PASS" for row in attempts))
        for row in timings + attempts:
            self.assertEqual(row["evidence"], "qemu-system")
            self.assertEqual(row["hardware"], "virtual")
            self.assertEqual(row["boot"], "arm-virt-direct-linux")
            self.assertEqual(row["a1_acceptance"], "NOT_VERIFIED")
            self.assertEqual(row["a1_power_to_reading_ns"], "UNKNOWN")
            self.assertEqual(row["a1_timing_error_ns"], "UNKNOWN")
            self.assertEqual(set(row["a1_unmeasured"].split(",")),
                             {"power-edge", "firmware", "sensor-startup", "panel-power",
                              "backlight", "visible-reading"})

    def test_failure_after_success_retains_guest_fault_and_removes_stale_series(self):
        def fail_second(kernel, trial):
            if trial == 1:
                return (30, 20, 10, 1, 2, 3, 10)
            path = Path("replay-2.log")
            path.write_text(trace("app_ns 10", "commit_failed 18300"))
            boot.log(path)

        Path("virtual-boot.tsv").write_text("old success\n")
        with patch.object(boot, "boot", fail_second), self.assertRaisesRegex(RuntimeError, "commit_failed"):
            boot.run("kernel")
        attempts = table("boot-attempts.tsv")
        self.assertEqual([row["qemu_result"] for row in attempts], ["PASS", "FAIL"])
        self.assertIn("replay-2.log: accel commit_failed 18300", attempts[1]["error"])
        self.assertFalse(Path("virtual-boot.tsv").exists())

    def test_interruption_cannot_leave_a_pass(self):
        with patch.object(boot, "boot", side_effect=KeyboardInterrupt), self.assertRaises(KeyboardInterrupt):
            boot.run("kernel")
        self.assertEqual(table("boot-attempts.tsv")[0]["qemu_result"], "INCOMPLETE")
        self.assertFalse(Path("virtual-boot.tsv").exists())


if __name__ == "__main__":
    unittest.main()
