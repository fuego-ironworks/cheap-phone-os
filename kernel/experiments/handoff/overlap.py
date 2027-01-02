"""QEMU-only test of concurrent ARM execution and exclusive display ownership."""
from pathlib import Path
import csv
import socket
import subprocess
import sys
import time

from transitions import classify
from chain import early, guest, layout, machine


def validate(serial, program, mode, images, flip=False):
    events = guest.events(serial)
    values = dict(events)
    page, prefix, expected, _ = guest.PROGRAMS[program]
    commit = "first_commit_ns" if prefix == "app" else prefix + "_commit_ns"
    stages = ["linux_signal", "before_userspace_changes", "pid1_ns", "first_page",
              "display_open_ns", "overlap_request_ns", "overlap_ack_ns", "overlap_written_ns", "overlap_active_ns", commit]
    if [name for name, _ in events if name in stages] != stages:
        raise RuntimeError(f"missing, duplicate or reordered handoff stage: {events}")
    if program == "accelerometer" and sum(k == "sample_ns" for k, _ in events) != 1:
        raise RuntimeError("missing or duplicate Linux sample")
    for name in values:
        if name.startswith("overlap_") and sum(k == name for k, _ in events) != 1:
            raise RuntimeError(f"duplicate marker: {name}")
    parked = mode == "park"
    core = (["core_still_on_ns"] if parked else
            ["core_off_seen_ns", "core_linux_mpidr", "core_linux_ns"])
    if ([key for key, _ in events if key.startswith("core_") or key == "overlap_active_ns"]
            != ["overlap_active_ns", *core] or "reclaim_failed" in values):
        raise RuntimeError("unexpected core handoff evidence")
    active = values["overlap_active_ns"]
    if parked:
        if values["core_still_on_ns"] <= active:
            raise RuntimeError("expected CPU to stay powered after takeover")
    elif (values["core_linux_mpidr"] != 1 or
          not active <= values["core_off_seen_ns"] < values["core_linux_ns"]):
        raise RuntimeError("missing power-down or Linux execution on the instrument core")
    if values["overlap_method"] != (2 if flip else 1):
        raise RuntimeError("wrong display method")
    if values["first_page"] != page or values["linux_signal"] != (2 if mode == "drop" else 1):
        raise RuntimeError("wrong program or control")
    if not (0 < values["before_userspace_changes"] <= values["overlap_open_changes"]
            <= values["overlap_changes"]):
        raise RuntimeError(f"no confirmed update inside Linux boot: {events}")
    if not (0 <= values["overlap_open_blanks"] <= values["overlap_blanks"] == int(mode == "drop")):
        raise RuntimeError("unexpected expiry")
    if not (0 < values["pid1_ns"] <= values["display_open_ns"] <= values["overlap_request_ns"]
            <= values["overlap_ack_ns"] <= values["overlap_written_ns"]
            <= values["overlap_active_ns"] <= values[commit]):
        raise RuntimeError("guest timestamp order")
    wait = values["overlap_ack_ns"] - values["overlap_request_ns"]
    if wait != values["overlap_wait_ns"] or wait >= 50_000_000:
        raise RuntimeError("release interval")
    if program == "accelerometer":
        if not (values["pid1_ns"] < values["sample_ns"] <= values["overlap_request_ns"]
                and values["overlap_active_ns"] - values["sample_ns"] < 100_000_000):
            raise RuntimeError("Linux did not replace the inherited image with a fresh sample")
        if any(k == "handoff_resample_ns" and not 0 < t < values["sample_ns"] for k, t in events):
            raise RuntimeError("retried without a newer reading")
        if mode in ("late", "drop"):
            guest.check_late_sensor(serial)

    # These four markers share the virtual ARM physical counter. Never
    # subtract one of them from Linux CLOCK_BOOTTIME or host time.
    hz = values["overlap_hz"]
    times = [values["overlap_" + k + "_tick"] for k in
             ("first", "kernel_seen", "changed", "release")]
    if hz <= 0 or times != sorted(set(times)) or times[0] <= 0:
        raise RuntimeError("invalid or wrapped virtual timer")
    if images[0] != "a1" or images[-1] != expected or "flat" not in images[1:-1]:
        raise RuntimeError(f"missing display transition: {images}")
    if ("expired" in images) != (mode == "drop"):
        raise RuntimeError(f"wrong blanking behavior: {images}")
    if mode == "late" and ("tilted" not in images or values["overlap_changes"] < 3):
        raise RuntimeError("instrument did not continue during delayed Linux sensor start")
    if mode == "drop" and (values["overlap_changes"] != 1 or
                           images[-2] != "expired" or images.count("expired") != 1):
        raise RuntimeError("failed to clear stalled instrument")
    return dict(program=program, mode=mode, method="flip" if flip else "copy",
                guest_pid1_us=values["pid1_ns"]//1000,
                guest_first_commit_us=values[commit]//1000,
                changes_before_userspace=values["before_userspace_changes"],
                changes_at_release=values["overlap_changes"], expires=values["overlap_blanks"],
                change_after_signal_us=(times[2]-times[1])*1000000//hz,
                request_to_ack_us=wait//1000,
                ack_to_written_us=(values["overlap_written_ns"]-values["overlap_ack_ns"])//1000,
                written_to_active_us=(values["overlap_active_ns"]-values["overlap_written_ns"])//1000,
                resampled=sum(k == "handoff_resample_ns" for k, _ in events),
                linux_sample_age_us=(active-values["sample_ns"])//1000 if program == "accelerometer" else "",
                core_result="still_powered" if parked else "reclaimed",
                worker_mpidr=values.get("core_linux_mpidr", ""),
                active_to_off_check_us="" if parked else (values["core_off_seen_ns"]-active)//1000,
                off_check_to_linux_cpu_us="" if parked else (values["core_linux_ns"]-values["core_off_seen_ns"])//1000,
                views=" ".join(images))


def run(kernel, program, mode, flip, conduit):
    label = f"overlap-{conduit}-{program}-{mode}-{'flip' if flip else 'copy'}"
    endpoint = Path("monitor.sock")
    endpoint.unlink(missing_ok=True)
    args = machine()
    virtualization = "on" if conduit == "smc" else "off"
    args[args.index("virt")] = f"virt,secure=off,virtualization={virtualization},gic-version=2"
    args.extend(["-smp", "2", "-accel", "tcg,thread=multi"])
    layout(args, kernel, program, overlap=mode, flip=flip, conduit=conduit)
    args.extend(["-serial", "stdio", "-qmp", f"unix:{endpoint},server=on,wait=off"])
    log = Path(label + ".log")
    capture = Path("current.ppm").resolve()
    _, prefix, expected, _ = guest.PROGRAMS[program]
    commit = "first_commit_ns" if prefix == "app" else prefix + "_commit_ns"
    views = {Path(name + ".ppm").read_bytes(): name
             for name in {"a1", "flat", "tilted", "expired", expected}}
    images = []
    mixed = []
    captures = 0
    print("Concurrent ARM handoff", label)
    launched = time.monotonic_ns()
    with log.open("wb", buffering=0) as output, subprocess.Popen(
            args, stdin=subprocess.PIPE, stdout=output) as vm:
        try:
            deadline = time.monotonic() + 12
            while b"running\n" not in log.read_bytes():
                if vm.poll() is not None or b"ERROR" in log.read_bytes() or time.monotonic() > deadline:
                    raise RuntimeError("ARM worker did not start")
                time.sleep(.01)
            if log.read_bytes() != f"{conduit} running\n".encode():
                raise RuntimeError("unexpected early CPU mode or PSCI method")
            with socket.socket(socket.AF_UNIX) as sock:
                sock.settimeout(4)
                sock.connect(str(endpoint))
                with sock.makefile("rwb", buffering=0) as stream:
                    early.command(stream, "qmp_capabilities")

                    def observe():
                        nonlocal captures
                        captures += 1
                        capture.unlink(missing_ok=True)
                        early.command(stream, "screendump", filename=str(capture))
                        pixels = capture.read_bytes()
                        view = views.get(pixels)
                        if view and (not images or images[-1] != view):
                            images.append(view)
                            Path(label + "-" + view + ".ppm").write_bytes(pixels)
                        return view

                    if observe() != "a1":
                        raise RuntimeError("wrong first reading")
                    early_verified = time.monotonic_ns()
                    vm.stdin.write(b"n")
                    vm.stdin.flush()
                    # After this single UART checkpoint neither CPU waits for
                    # a capture. An in-progress simplefb copy may be sampled.
                    deadline = time.monotonic() + 12
                    while time.monotonic() < deadline:
                        serial = guest.log(log)
                        events = dict(guest.events(serial))
                        if "reclaim_failed" in events:
                            raise RuntimeError("CPU return failed")
                        finished = "core_linux_ns" in events or "core_still_on_ns" in events
                        committed = commit in events and finished
                        view = observe()
                        if view is None:
                            if len(mixed) >= 32:
                                raise RuntimeError("excessive partial captures")
                            path = Path(f"{label}-partial-{len(mixed)}.ppm")
                            capture.replace(path)
                            mixed.append(path)
                        if committed and view == expected:
                            break
                        time.sleep(.004)
                    else:
                        raise RuntimeError("no confirmed Linux frame")
                    early.command(stream, "quit")
        finally:
            if vm.poll() is None:
                vm.terminate()
            try:
                vm.wait(timeout=3)
            except subprocess.TimeoutExpired:
                vm.kill()
            endpoint.unlink(missing_ok=True)
            print("Observed", images, "partial captures", len(mixed))
            print(log.read_text(errors="replace")[-2600:])
    result = validate(guest.log(log), program, mode, images, flip)
    references = {name: data for data, name in views.items()}
    runs = [classify(path, references, mode, expected) for path in mixed]
    result["conduit"] = conduit
    result["host_launch_to_early_check_us"] = (early_verified - launched)//1000
    if flip and mixed:
        raise RuntimeError("a virtual address flip exposed a partial frame")
    result["captures"] = captures
    result["mixed_captures"] = len(runs)
    result["most_runs"] = max(runs, default=0)
    print("PASS", result)
    return result


if __name__ == "__main__":
    image = Path(sys.argv[1]).resolve()
    scenarios = [(p, "change") for p in guest.PROGRAMS]
    scenarios.extend([("accelerometer", "late"), ("accelerometer", "drop")])
    with Path("overlap.tsv").open("w") as output:
        writer = None
        trials = [(p, m, c) for p, m in scenarios for c in ("hvc", "smc")]
        trials.extend([("accelerometer", "park", c) for c in ("hvc", "smc")])
        for index, (program, mode, conduit) in enumerate(trials):
            order = (False, True) if (index + index // 2) % 2 == 0 else (True, False)
            for flip in ((True,) if mode == "park" else order):
                row = run(image, program, mode, flip, conduit)
                if writer is None:
                    writer = csv.DictWriter(output, row, delimiter="\t", lineterminator="\n")
                    writer.writeheader()
                writer.writerow(row)
                output.flush()
