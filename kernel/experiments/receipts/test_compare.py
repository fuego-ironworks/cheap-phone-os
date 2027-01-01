"""Synthetic receipt rejection tests. Never counted as ARM build results."""
import contextlib
import io
from pathlib import Path
import tempfile
import unittest

import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'minimal'))
from compare import REQUIRED, compare


class Builds(unittest.TestCase):
    def setUp(self):
        workspace = tempfile.TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.root = Path(workspace.name)
        self.trim = self.root / "donor-trimmed"
        keep = "".join(f"CONFIG_{item}=y\n" for item in REQUIRED)
        keep += 'CONFIG_ANDROID_BINDER_DEVICES="binder,hwbinder,vndbinder"\n'
        removed = """
        INPUT_JOYSTICK INPUT_TABLET HID_WIIMOTE HID_NINTENDO HID_THRUSTMASTER
        HID_DRAGONRISE HID_GREENASIA HID_WACOM HID_PICOLCD SND_USB
        USB_NET_DRIVERS PPP JOYSTICK_XPAD TABLET_USB_ACECAD SND_USB_AUDIO
        USB_USBNET PPPOE
        """.split()
        for name in ("stage0", "trimmed"):
            folder = self.root / ("donor-" + name)
            folder.mkdir()
            extra = "".join(f"CONFIG_{item}=y\n" for item in removed) if name == "stage0" else ""
            (folder / "kernel.config").write_text(keep + extra)
            (folder / "source").write_text("test-source\n")
            (folder / "zImage").write_bytes(bytes(36) + bytes.fromhex("18286f01") + name.encode())

    def test_receipt(self):
        with contextlib.redirect_stdout(io.StringIO()):
            compare(self.root)
        self.assertIn("CONFIG_PPP\ty\tn\n", (self.root / "changes.tsv").read_text())
        self.assertIn("trimmed\t47\t", (self.root / "images.tsv").read_text())

    def test_unsafe_or_incomplete_trim(self):
        path = self.trim / "kernel.config"
        original = path.read_text()
        for key in ("ANDROID_BINDER_IPC", "ANDROID_BINDERFS", "ANDROID_BINDER_DEVICES",
                    "THERMAL", "CHARGER_MANAGER", "SPRD_SENSOR_HUB", "TOUCHSCREEN_ADAPTIVE",
                    "DRM_SPRD", "SPRD_WATCHDOG_PMIC", "PPP", "SND_USB_AUDIO"):
            with self.subTest(key=key):
                path.write_text(original + f"CONFIG_{key}=m\n")
                with self.assertRaisesRegex(ValueError, key):
                    compare(self.root)

    def test_mixed_sources(self):
        (self.trim / "source").write_text("different\n")
        with self.assertRaisesRegex(ValueError, "mismatch"):
            compare(self.root)

    def test_bad_image(self):
        (self.trim / "zImage").write_bytes(b"stub")
        with self.assertRaisesRegex(ValueError, "magic"):
            compare(self.root)


if __name__ == "__main__":
    unittest.main()
