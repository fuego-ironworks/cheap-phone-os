"""Boot ARM Linux and sample the *virtual display* through the QEMU monitor.

Run in the output directory containing the initramfs and host oracle PPMs.
Only the test kernel includes a replay device. The ramdisk has four native programs.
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
    headless = trial == -1
    path = Path("no-display.log" if headless else "absent.log" if absent else f"replay-{trial}.log")
    path.unlink(missing_ok=True)
    serial = "console=ttyAMA0 rdinit=/init panic=1 loglevel=4"
    if absent:
        serial += " test.no_accelerometer"
    args = ["qemu-system-arm", "-M", "virt", "-cpu", "cortex-a15", "-m", "256M",
            "-nic", "none", "-no-reboot", "-nodefaults", "-display", "none",
            "-global", "virtio-mmio.force-legacy=false",
            *([] if headless else ["-device", "virtio-gpu-device,xres=720,yres=1280,edid=off"]),
            "-device", "virtio-tablet-device",
            "-serial", "file:" + str(path), "-qmp", "stdio",
            "-kernel", kernel, "-initrd", "accelerometer.cpio.gz", "-append", serial]
    start = time.monotonic_ns()
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as vm:
        try:
            command(vm, "qmp_capabilities")
            print("input devices", command(vm, "query-mice"))
            if headless:
                check_no_display(vm, path)
            elif absent:
                wait_for_missing(vm, path)
                exercise(vm, path, absent=True)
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
    if any(error in text for error in ["Kernel panic", "Oops:", "clock_failed", "division_fault", "commit_failed", "mount_failed",
                                      "spawn_failed", "exec_failed", "directory_failed",
                                      "child_exited", "send_failed"]):
        raise RuntimeError("guest error")
    return text


def check_no_display(vm, path):
    # Retain the replay sensor and both children. Only the video device is absent.
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        serial = log(path)
        if ("accel first_commit" in serial or "accel missing_sensor" in serial
                or "accel buffers_ns" in serial or vm.poll() is not None):
            raise RuntimeError("unexpected result without a video device")
        if all(re.search("accel " + name + r" [0-9]+\s", serial)
               for name in ("missing_screen", "files_ready_ns", "unshown_sample_ns")):
            print("QEMU no display: sensor readable and Files loaded, no instrument commit")
            return
        time.sleep(.025)
    raise RuntimeError("missing no-display evidence")


def wait_for_missing(vm, path):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        serial = log(path)
        if "accel waiting_for_sample_ns" in serial and "accel input_ready_ns" in serial:
            if ("accel missing_sensor" not in serial or "accel first_commit" in serial
                    or vm.poll() is not None):
                raise RuntimeError("absent sensor committed a reading or guest exited")
            print("QEMU missing sensor: no initial commit")
            return
        time.sleep(.05)
    raise RuntimeError("missing sensor diagnostic absent")


def gesture(vm, x, y, end=None, *, contact):
    def position(a, b):
        return [{"type": "abs", "data": {"axis": k, "value": round(v*32767/limit)}}
                for k, v, limit in [("x", a, 719), ("y", b, 1279)]]

    def button(pressed):
        return {"type": "btn", "data": {"button": contact, "down": pressed}}

    command(vm, "input-send-event", events=position(x, y) + [button(True)])
    if end:
        command(vm, "input-send-event", events=position(*end))
    command(vm, "input-send-event", events=[button(False)])


def exercise(vm, path, absent=False):
    def verify(view, *touch):
        expected = Path(view + ".ppm").read_bytes()
        output = Path("guest-" + view + ".ppm")
        gesture(vm, *touch, contact="touch" if absent else "left")
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            log(path)
            command(vm, "screendump", filename=str(output.resolve()))
            if output.read_bytes() == expected:
                print("QEMU gesture verified", view)
                return
            time.sleep(.02)
        raise RuntimeError("gesture failed to display " + view)

    if "accel input_ready_ns" not in log(path) or "accel home_ns" in log(path):
        raise RuntimeError("touch missing or Home launched prematurely")
    verify("home", 350, 950, (350, 400))
    verify("home-files", 600, 500, (100, 500))
    verify("files", 360, 540)
    verify("notes", 360, 266)
    verify("level", 360, 266)
    verify("notes", 630, 1225)
    verify("files", 350, 400, (350, 950))
    verify("welcome", 360, 367)
    verify("home-files", 350, 950, (350, 400))
    verify("home", 100, 500, (600, 500))
    if absent:
        if "accel first_commit" in log(path):
            raise RuntimeError("absent sensor committed a reading")
    else:
        verify("tilted", 360, 540)
    if log(path).count("accel files_pid ") != 1 or log(path).count("accel app_pid ") != 1:
        raise RuntimeError("expected one process per app")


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
    deadline = time.monotonic() + 2
    required = ["input_ready_ns", "files_ready_ns"]
    if check_motion:
        required.append("recovered_ns")
    while not all(re.search(r"accel " + event + r" [0-9]+\s", log(path))
                  for event in required) and time.monotonic() < deadline:
        time.sleep(.005)
    times = {k: int(v) for k, v in re.findall(r"accel (\w+) (\d+)", log(path))}
    order = ["pid1_ns", "app_ns", "buffers_ns", "sample_ns", "first_commit_ns"]
    if check_motion:
        order += ["expired_ns", "recovered_ns"]
    values = [times[event] for event in order]
    if (values != sorted(values) or values[0] <= 0
            or not 1 < times["app_pid"] < times["files_pid"]
            or not values[0] <= times["files_ns"] <= times["files_ready_ns"]
            or not values[0] <= times["input_ready_ns"]):
        raise RuntimeError(times)
    if check_motion:
        exercise(vm, path)
    ready = max(values[4], times["files_ready_ns"], times["input_ready_ns"])
    return (first_ns, values[4], values[4] - values[0], values[1] - values[0],
            times["files_ready_ns"] - values[0], times["input_ready_ns"] - values[0],
            ready - values[0])


if __name__ == "__main__":
    rows = [boot(sys.argv[1], trial) for trial in range(1, 11)]
    boot(sys.argv[1], 0)
    boot(sys.argv[1], -1)
    names = ["host_launch_to_verified_pixels_ns", "guest_boot_clock_at_commit_ns",
             "guest_pid1_to_commit_ns", "guest_pid1_to_app_ns",
             "guest_pid1_to_files_ready_ns", "guest_pid1_to_input_ns", "guest_pid1_to_all_ns"]
    with Path("virtual-boot.tsv").open("w") as output:
        print("trial", *names, sep="\t", file=output)
        for i, row in enumerate(rows, 1):
            print(i, *row, sep="\t", file=output)
    for name, series in zip(names, zip(*rows)):
        print("QEMU only", name, "n", len(series), "min", min(series),
              "median", statistics.median(series), "max", max(series))
