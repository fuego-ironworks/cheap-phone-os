"""Boot ARM Linux and sample the *virtual display* through the QEMU monitor.

Run in the output directory containing the initramfs and host oracle PPMs.
Only the test kernel includes a replay device. The ramdisk has four native programs.
"""
import csv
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
    absent = trial == "no-sensor"
    headless = trial == "no-display"
    path = Path(f"replay-{trial}.log" if isinstance(trial, int) else f"{trial}.log")
    path.unlink(missing_ok=True)
    serial = "console=ttyAMA0 rdinit=/init panic=1"
    serial += " loglevel=7" if trial == "late-sensor" else " loglevel=4"
    if absent:
        serial += " test.no_accelerometer"
    elif trial == "late-sensor":
        serial += " test.late_accelerometer"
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
            if headless or absent:
                wait_for_control(vm, path, trial)
                if absent:
                    exercise(vm, path, absent=True)
                result = None
            else:
                result = capture(vm, start, path, trial == 1)
            if vm.poll() is not None:
                raise RuntimeError("guest exited during boot test")
        except Exception:
            if vm.poll() is None:
                for diagnostic in ("info registers", "info qtree"):
                    try:
                        msg = command(vm, "human-monitor-command", **{"command-line": diagnostic})
                        print(msg[:1400])
                    except Exception as error:
                        print("monitor diagnostics unavailable", error)
                        break
            raise
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=3)
            except subprocess.TimeoutExpired:
                vm.kill()
            if path.exists():
                print(path.read_text(errors="replace")[-5500:])
    # Recheck the complete trace, including any events after the last poll.
    serial = log(path)
    if headless or absent:
        if not control_ready(serial, trial):
            raise RuntimeError(f"incomplete {trial} trace")
    elif trial == "late-sensor":
        check_late_sensor(serial)
    return result


def log(path):
    text = path.read_text(errors="replace") if path.exists() else ""
    faults = ("Kernel panic", "Oops:", "clock_failed", "division_fault", "commit_failed",
              "mount_failed", "spawn_failed", "exec_failed", "directory_failed",
              "child_exited", "send_failed")
    for line in text.splitlines():
        if any(error in line for error in faults):
            raise RuntimeError(f"{path}: {line}")
    return text


def control_ready(serial, trial):
    # The guest emits all three first-frame markers only after a successful
    # presentation. Neither missing-device case can have even one of them.
    forbidden = {"buffers_ns", "sample_ns", "first_commit_ns", "expired_ns", "recovered_ns"}
    if trial == "no-display":
        required = ("missing_screen", "files_ready_ns", "unshown_sample_ns")
        forbidden.update(("missing_sensor", "waiting_for_sample_ns", "home_commit_ns", "files_commit_ns"))
    else:
        required = ("missing_sensor", "waiting_for_sample_ns", "input_ready_ns")
        forbidden.add("unshown_sample_ns")
    for event in re.findall(r"accel (\w+)", serial):
        if event in forbidden:
            raise RuntimeError(f"{trial}: unexpected {event}")
    return all(re.search(rf"accel {event} [1-9]\d*\s", serial) for event in required)


def wait_for_control(vm, path, trial):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if vm.poll() is not None:
            raise RuntimeError(f"{trial}: guest exited")
        if control_ready(log(path), trial):
            return
        time.sleep(.025)
    raise RuntimeError(f"incomplete {trial} trace")


def check_late_sensor(serial):
    events = re.findall(r"accel (\w+) (\d+)", serial)
    times = {k: int(v) for k, v in events}
    order = ["app_ns", "first_read_ns", "waiting_for_sample_ns", "buffers_ns",
             "sample_ns", "first_commit_ns"]
    # buffers_ns is printed on commit but timestamps the earlier screen open.
    if ([k for k, _ in events if k in order] != order or "missing_sensor" in times
            or times["waiting_for_sample_ns"] - times["buffers_ns"] < 1_000_000_000
            or not times["app_ns"] <= times["first_read_ns"] <= times["waiting_for_sample_ns"]
            or times["sample_ns"] - times["first_read_ns"] < 1_500_000_000
            or not times["waiting_for_sample_ns"] < times["sample_ns"] <= times["first_commit_ns"]):
        raise RuntimeError(f"late-sensor: expected wait then fresh replay and commit, got {events}")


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
    if not absent:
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


def scope(trial):
    # A recorded vector acquires a new guest timestamp at read time. Neither
    # clock observes either endpoint of the physical power-to-light interval.
    return dict(execution="full-system", hardware="virtual", evidence="qemu-system",
                boot="arm-virt-direct-linux",
                sensor={"no-sensor": "absent", "late-sensor": "a1-replay-after-1500ms",
                        1: "a1-replay+synthetic-motion"}.get(trial, "a1-replay"),
                display="absent" if trial == "no-display" else "virtio-gpu",
                a1_unmeasured="power-edge,firmware,sensor-startup,panel-power,backlight,visible-reading",
                a1_power_to_reading_ns="UNKNOWN", a1_timing_error_ns="UNKNOWN",
                a1_acceptance="NOT_VERIFIED")


def save(path, rows):
    tmp = path.with_suffix(".tmp")
    with tmp.open("w", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=rows[0], delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    tmp.replace(path)


def run(kernel):
    timings = Path("virtual-boot.tsv")
    attempts = Path("boot-attempts.tsv")
    timings.unlink(missing_ok=True)
    attempts.unlink(missing_ok=True)
    print("QEMU direct Linux boot with replay and virtual display controls.")
    print("A1 power edge, firmware, sensor startup, panel and backlight unmeasured."
          " Physical time and timing error UNKNOWN.")
    rows, records = [], []
    for trial in (*range(1, 11), "no-sensor", "no-display", "late-sensor"):
        record = dict(trial=trial, qemu_result="INCOMPLETE", error="", **scope(trial))
        records.append(record)
        save(attempts, records)
        try:
            row = boot(kernel, trial)
        except Exception as error:
            record.update(qemu_result="FAIL", error=" ".join(f"{type(error).__name__}: {error}".split()))
            save(attempts, records)
            raise
        record.update(qemu_result="PASS")
        save(attempts, records)
        print("QEMU", trial, "PASS", record["sensor"], record["display"])
        if isinstance(trial, int):
            rows.append(row)

    # Only the ten ordinary boots contribute to the timing distribution.
    names = ["host_launch_to_verified_pixels_ns", "guest_boot_clock_at_commit_ns",
             "guest_pid1_to_commit_ns", "guest_pid1_to_app_ns",
             "guest_pid1_to_files_ready_ns", "guest_pid1_to_input_ns", "guest_pid1_to_all_ns"]
    save(timings, [dict(trial=i, **dict(zip(names, row, strict=True)), **scope(i))
                   for i, row in enumerate(rows, 1)])
    for name, series in zip(names, zip(*rows)):
        print("QEMU only", name, "n", len(series), "min", min(series),
              "median", statistics.median(series), "max", max(series))


if __name__ == "__main__":
    run(sys.argv[1])
