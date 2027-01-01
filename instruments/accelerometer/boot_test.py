"""Boot ARM Linux and sample the *virtual display* through the QEMU monitor.

Run in the output directory containing the initramfs and host oracle PPMs.
Only the test kernel includes a replay device. The ramdisk has one init ELF.
"""
import hashlib
import json
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time


def command(vm, name, **arguments):
    vm.stdin.write(json.dumps({"execute": name, "arguments": arguments}) + "\n")
    vm.stdin.flush()
    while True:
        line = vm.stdout.readline()
        if not line:
            raise RuntimeError("QEMU monitor closed")
        response = json.loads(line)
        if "error" in response:
            raise RuntimeError(response)
        if "return" in response:
            return response["return"]


def boot(kernel, trial):
    absent = trial == 0
    path = Path("absent.log" if absent else f"replay-{trial}.log")
    path.unlink(missing_ok=True)
    serial = "console=ttyAMA0 rdinit=/init panic=1 loglevel=4"
    if absent:
        serial += " test.no_accelerometer"
    args = ["qemu-system-arm", "-M", "virt", "-cpu", "cortex-a15", "-m", "256M",
            "-nic", "none", "-no-reboot", "-nodefaults", "-display", "none",
            "-global", "virtio-mmio.force-legacy=false",
            "-device", "virtio-gpu-device,xres=720,yres=1280,edid=off",
            "-serial", "file:" + str(path), "-qmp", "stdio",
            "-kernel", kernel, "-initrd", "accelerometer.cpio.gz", "-append", serial]
    start = time.monotonic_ns()
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as vm:
        try:
            command(vm, "qmp_capabilities")
            if absent:
                wait_for_missing(vm, path)
            else:
                return capture(vm, start, path, trial == 1)
        except Exception:
            if vm.poll() is None:
                for diagnostic in ("info registers", "info qtree"):
                    msg = command(vm, "human-monitor-command", **{"command-line": diagnostic})
                    print(msg[:1400])
            raise
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=3)
            except subprocess.TimeoutExpired:
                vm.kill()
            if path.exists():
                print(path.read_text(errors="replace")[-5500:])


def log(path):
    text = path.read_text(errors="replace") if path.exists() else ""
    if any(error in text for error in ["Kernel panic", "Oops:", "clock_failed", "division_fault", "commit_failed", "mount_failed"]):
        raise RuntimeError("guest error")
    return text


def wait_for_missing(vm, path):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        serial = log(path)
        if "accel waiting_for_sample_ns" in serial:
            if ("accel missing_sensor" not in serial or "accel first_commit" in serial
                    or vm.poll() is not None):
                raise RuntimeError("absent sensor committed a reading or guest exited")
            print("QEMU missing sensor: no initial commit")
            return
        time.sleep(.05)
    raise RuntimeError("missing sensor diagnostic absent")


def capture(vm, start, path, check_motion):
    poses = ("a1", "flat", "expired", "tilted") if check_motion else ("a1",)
    for pose in poses:
        expected = Path(pose + ".ppm").read_bytes()
        output = Path("guest-" + pose + ".ppm")
        deadline = time.monotonic() + (10 if pose == "a1" else 4)
        while time.monotonic() < deadline:
            serial = log(path)
            if "accel first_commit_ns" in serial:
                command(vm, "screendump", filename=str(output.resolve()))
                actual = output.read_bytes()
                if actual == expected:
                    elapsed = time.monotonic_ns() - start
                    if pose == "a1":
                        first_ns = elapsed
                    print(f"QEMU virtual scanout {pose} matches all pixels "
                          f"host_observation_ns={elapsed} sha256={hashlib.sha256(actual).hexdigest()}")
                    break
            time.sleep(.005 if pose == "a1" else .025)
        else:
            raise RuntimeError("missing virtual scanout: " + pose)
    deadline = time.monotonic() + 1
    while check_motion and "accel recovered_ns" not in log(path) and time.monotonic() < deadline:
        time.sleep(.01)
    times = dict(re.findall(r"accel (\w+_ns) (\d+)", log(path)))
    order = ["pid1_ns", "buffers_ns", "sample_ns", "first_commit_ns"]
    if check_motion:
        order += ["expired_ns", "recovered_ns"]
    values = [int(times[event]) for event in order]
    if values != sorted(values) or values[0] <= 0:
        raise RuntimeError(times)
    return first_ns, values[3], values[3] - values[0]


if __name__ == "__main__":
    rows = [boot(sys.argv[1], trial) for trial in range(1, 11)]
    boot(sys.argv[1], 0)
    names = ["host_launch_to_verified_pixels_ns", "guest_boot_clock_at_commit_ns",
             "guest_pid1_to_commit_ns"]
    with Path("virtual-boot.tsv").open("w") as output:
        print("trial", *names, sep="\t", file=output)
        for i, row in enumerate(rows, 1):
            print(i, *row, sep="\t", file=output)
    for name, series in zip(names, zip(*rows)):
        print("QEMU only", name, "n", len(series), "min", min(series),
              "median", statistics.median(series), "max", max(series))
