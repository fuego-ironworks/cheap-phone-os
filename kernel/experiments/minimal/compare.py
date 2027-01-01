"""Compare like-for-like ARM donor builds. No timing or physical claims."""
import argparse
from hashlib import sha256
from pathlib import Path
import re


REQUIRED = """
ARM ARCH_SPRD AEABI VFP BINFMT_ELF BLK_DEV_INITRD RD_GZIP KERNEL_GZIP
DEVTMPFS PROC_FS SYSFS TMPFS SHMEM INOTIFY_USER SERIAL_SPRD_CONSOLE
ANDROID ANDROID_BINDER_IPC ANDROID_BINDERFS ASHMEM
INPUT_EVDEV TOUCHSCREEN_ADAPTIVE TOUCHSCREEN_ADAPTIVE_VENDOR_FOCALTECH
HID_GENERIC USB_HID USB_GADGET I2C_SPRD DRM DRM_SPRD DRM_KMS_HELPER
SPRD_MAILBOX SPRD_SIPC SPRD_SYSTIMER SPRD_SENSOR_HUB IIO
MMC MMC_BLOCK EXT4_FS F2FS_FS NET NETFILTER SECURITY_SELINUX DM_VERITY
REGULATOR POWER_SUPPLY CHARGER_MANAGER CHARGER_FAN54015 THERMAL
SPRD_DEDICATE_THERMAL WATCHDOG SPRD_WATCHDOG_FIQ SPRD_WATCHDOG_PMIC
""".split()


def load_config(path):
    return dict(line.split("=", 1) for line in path.read_text().splitlines()
                if line.startswith("CONFIG_"))


def check(variant, directory):
    settings = load_config(directory / "kernel.config")
    required = {"CONFIG_" + name: "y" for name in REQUIRED}
    required["CONFIG_ANDROID_BINDER_DEVICES"] = '"binder,hwbinder,vndbinder"'
    fragment = Path(__file__).with_name("trim.config").read_text()
    cuts = re.findall(r"^# (CONFIG_\w+) is not set$", fragment, re.M)
    if not cuts:
        raise ValueError("empty trim list")
    cuts += ["CONFIG_JOYSTICK_XPAD", "CONFIG_TABLET_USB_ACECAD",
             "CONFIG_SND_USB_AUDIO", "CONFIG_USB_USBNET", "CONFIG_PPPOE"]
    for key in cuts:
        if key in required:
            raise ValueError("attempt to cut " + key)
        required[key] = "n" if variant == "trimmed" else "y"
    errors = [f"{key} expected {want}, found {settings.get(key, 'n')}"
              for key, want in required.items() if settings.get(key, "n") != want]
    if errors:
        raise ValueError(variant + "\n" + "\n".join(errors))
    return settings


def compare(root):
    configs = []
    sizes = []
    sources = []
    report = ["variant\tzImage_bytes\tbuiltin_options\tmodule_options\tzImage_sha256"]
    for variant in ("stage0", "trimmed"):
        directory = root / ("donor-" + variant)
        sources.append((directory / "source").read_text())
        settings = check(variant, directory)
        configs.append(settings)
        image = (directory / "zImage").read_bytes()
        if image[36:40] != bytes.fromhex("18286f01"):
            raise ValueError("missing ARM zImage magic in " + variant)
        sizes.append(len(image))
        values = list(settings.values())
        report.append(f"{variant}\t{len(image)}\t{values.count('y')}\t{values.count('m')}"
                      f"\t{sha256(image).hexdigest()}")
    if not sources[0] or sources[0] != sources[1]:
        raise ValueError("source, donor or toolchain mismatch")
    a, b = configs
    changes = ["option\tstage0\ttrimmed"]
    for key in sorted(a.keys() | b.keys()):
        if a.get(key) != b.get(key):
            changes.append(f"{key}\t{a.get(key, 'n')}\t{b.get(key, 'n')}")
    for name, lines in (("images", report), ("changes", changes)):
        (root / (name + ".tsv")).write_text("\n".join(lines) + "\n")
    print("\n".join(report))
    print(f"zImage bytes saved: {sizes[0] - sizes[1]}, changed options: {len(changes) - 1}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("variant", choices=["stage0", "trimmed", "compare"])
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.variant == "compare":
        compare(args.directory)
    else:
        check(args.variant, args.directory)
