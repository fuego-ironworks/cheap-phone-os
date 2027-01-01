"""Host regression tests. The separate QEMU job supplies the actual boots."""
from contextlib import redirect_stdout
import csv
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

import boot_test as boot


def trace(*events):
    return "".join(f"accel {event}\n" for event in events)


class Controls(unittest.TestCase):
    def test_display_evidence(self):
        records = ["pitch_bytes 2880", "buffer_bytes 3686400"] * 2 + ["new_pages 0"] * 4
        for i, renderer in enumerate([0]*9 + [3]*3 + [2]*2 + [3]*2 + [1]*6 + [3]*2 + [0]):
            if i in (0, 9, 10, 11, 12, 14, 15, 16, 22, 23, 24):
                records.append(f"focus_ns {i*100+1}")
            records += [f"commit_ns {i*100+50}", f"renderer {renderer}",
                        f"copy_bytes {984960 if 2 <= i < 9 else 3686400}", "copy_ns 5",
                        f"resident_pages {901 if i < 9 else 902 if i < 12 else 903 if i < 16 else 904}"]
        serial = trace(*records, "idle_pages 904")
        with redirect_stdout(io.StringIO()):
            self.assertEqual(boot.display_costs(serial), 18*3686400 + 7*984960)
        for bad in (serial.replace("pitch_bytes 2880", "pitch_bytes 3000", 1),
                    serial.replace("copy_bytes 984960", "copy_bytes 3686400", 1),
                    serial.replace("idle_pages 904", "idle_pages 3604"),
                    serial.replace("focus_ns 1\n", "missing 1\n"),
                    serial + trace("pending_clear_ns 5"), serial + trace("skipped_request 0"),
                    serial + trace("renderer 0"), serial[:-2]):
            with self.assertRaises(RuntimeError):
                boot.display_costs(bad)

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
        for event in ("home_commit_ns", "files_commit_ns", "chat_commit_ns",
                      "files_wait_commit_ns", "pending_clear_ns", "display_open_ns"):
            with self.assertRaisesRegex(RuntimeError, event):
                boot.control_ready(cases["no-display"] + trace(event + " 7"), "no-display")

    def test_gesture_sequences_exercise_the_selected_program(self):
        vm = Mock()
        vm.poll.return_value = None
        path = Path("trace.log")
        serial = trace("input_ready_ns 2", "files_pid 3", "chat_pid 4", "app_pid 5")
        with patch.object(boot, "verifier") as factory, patch.object(boot, "log", return_value=serial):
            boot.exercise(vm, path)
            self.assertEqual(factory.return_value.call_args.args[0], "tilted")
        for trial, views in [
            ("fastchat", ["chat", "chat-h", "chat-hi", "home-chat", "chat-hi", "chat-h"]),
            ("no-storage", ["files-wait", "home-files"]),
            ("material-files", ["files", "notes", "level"])
        ]:
            with patch.object(boot, "verifier") as factory, patch.object(boot, "log"), \
                    patch.object(boot, "validate_selected", return_value=True):
                boot.verify_selected(vm, path, trial)
                self.assertEqual([call.args[0] for call in factory.return_value.call_args_list], views)

    def test_picker_delays_app_launch(self):
        menu = trace("first_page 3", "home_ns 3", "home_commit_ns 4")
        boot.validate_picker(menu, opened=False)
        opened = menu + trace("chat_ns 5", "chat_commit_ns 6")
        boot.validate_picker(opened, opened=True)
        with self.assertRaises(RuntimeError):
            boot.validate_picker(opened, opened=False)
        with self.assertRaises(RuntimeError):
            boot.validate_picker(menu + trace("files_ns 4"), opened=False)

    def test_selected_isolation(self):
        chat = trace("pid1_ns 1", "first_page 2", "chat_ns 3", "chat_pid 2",
                     "display_open_ns 3", "chat_commit_ns 4", "input_ready_ns 2")
        boot.validate_selected(chat, "fastchat")
        boot.validate_selected(chat + trace("home_ns 5", "chat_commit_ns 6"), "fastchat")
        for extra in ("app_ns", "chat_pid", "files_ns", "files_commit_ns", "missing_sensor"):
            with self.assertRaises(RuntimeError):
                boot.validate_selected(chat + trace(extra + " 8"), "fastchat")
        with self.assertRaises(RuntimeError):
            boot.validate_selected(trace("first_page 1") + chat, "fastchat")
        with self.assertRaises(RuntimeError):
            boot.validate_selected(chat + trace("home_ns 5"), "fastchat", polling=True)
        waiting = trace("pid1_ns 1", "first_page 1", "files_ns 2", "files_pid 2",
                        "input_ready_ns 3", "display_open_ns 4",
                        "storage_wait_ns 5", "files_wait_commit_ns 6")
        boot.validate_selected(waiting, "no-storage")
        with self.assertRaises(RuntimeError):
            boot.validate_selected(waiting + trace("files_ready_ns 10"), "no-storage")

    def test_selected_files_must_be_open_before_the_first_successful_frame(self):
        opened = trace("pid1_ns 1", "first_page 1", "files_ns 2", "files_pid 2",
                       "input_ready_ns 3", "display_open_ns 4", "files_ready_ns 5")
        valid = opened + trace("files_commit_ns 6", "files_commit_ns 7")
        self.assertTrue(boot.validate_selected(valid, "material-files"))
        for bad in (valid.replace("files_commit_ns 6", "files_commit_ns 4"),
                    valid.replace("display_open_ns 4", "display_open_ns 8"),
                    valid + trace("chat_commit_ns 8"), valid + trace("files_ready_ns 9")):
            with self.assertRaises(RuntimeError):
                boot.validate_selected(bad, "material-files")

    def test_files_without_display_waits_for_complete_independent_markers(self):
        opened = trace("pid1_ns 1", "first_page 1", "files_ns 2", "files_pid 2",
                       "input_ready_ns 3", "files_ready_ns 5")
        complete = opened + trace("missing_screen 60")
        vm = Mock()
        vm.poll.return_value = None
        with patch.object(boot, "log", side_effect=[opened, complete[:-2], complete]) as log:
            boot.verify_selected(vm, Path("guest.log"), "files-no-display")
            self.assertEqual(log.call_count, 3)
        for event in ("files_commit_ns", "display_open_ns", "pending_clear_ns"):
            with self.assertRaises(RuntimeError):
                boot.validate_selected(complete + trace(event + " 9"), "files-no-display")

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
        self.volume = self.enterContext(patch.object(boot, "make_volume"))

    def test_volume_failure_cannot_leave_a_stale_pass(self):
        reports = [Path("virtual-boot.tsv"), Path("boot-attempts.tsv")]
        for report in reports:
            report.write_text("old success\n")
        self.volume.side_effect = OSError("no disk")
        with self.assertRaisesRegex(OSError, "no disk"):
            boot.run("kernel")
        self.assertFalse(any(report.exists() for report in reports))

    def test_even_fast_replays_leave_physical_error_unknown(self):
        with patch.object(boot, "boot", return_value=(30, 20, 10, 1, 2, 3, 10)):
            boot.run("kernel")
        timings = table("virtual-boot.tsv")
        attempts = table("boot-attempts.tsv")
        self.assertEqual([row["trial"] for row in timings], [str(i) for i in range(1, 11)])
        self.assertEqual(len(attempts), 18)
        self.assertEqual(attempts[17]["first_program"], "home")
        self.assertEqual([row["first_program"] for row in attempts[13:17]],
                         ["fastchat", "material-files", "material-files", "material-files"])
        self.assertEqual([row["trial"] for row in attempts[10:13]],
                         ["no-sensor", "no-display", "late-sensor"])
        self.assertEqual(attempts[10]["sensor"], "absent")
        self.assertEqual(attempts[11]["display"], "absent")
        self.assertEqual(attempts[12]["sensor"], "a1-replay-after-1500ms")
        self.assertEqual(attempts[13]["storage"], "absent")
        self.assertEqual(attempts[14]["storage"], "virtio-ext2-ro-attached")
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
