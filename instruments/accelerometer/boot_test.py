"""Boot ARM Linux and sample the *virtual display* through the QEMU monitor.

Run in the output directory containing the initramfs and host oracle PPMs.
Only the test kernel includes a replay device. The ramdisk has five native programs.
"""
import csv
from dataclasses import dataclass
import hashlib
import itertools
import json
from pathlib import Path
import re
import statistics
import subprocess
import sys
import time
import tempfile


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


def make_volume():
    # This image is outside the ramdisk. Only this expendable test disk has
    # its initially empty lost+found removed for exact host directory parity.
    with tempfile.TemporaryDirectory(dir=".") as temp:
        files = Path(temp, "public")
        (files/"Notes").mkdir(parents=True)
        (files/"Notes/level.txt").write_text("Place the phone flat.\nTilt it to check the axes.\n")
        (files/"welcome.txt").write_text("Welcome to Cheap Phone OS.\n")
        disk = Path(temp, "volume.img")
        subprocess.run(["mke2fs", "-q", "-F", "-t", "ext2", "-d", files, disk, "8M"], check=True)
        subprocess.run(["debugfs", "-w", "-R", "rmdir /lost+found", disk], check=True)
        disk.replace("public.img")


# Page, renderer marker prefix, first usable frame and corresponding Home card.
PROGRAMS = {
    "accelerometer": (0, "app", "a1", "home"),
    "fastchat": (2, "chat", "chat", "home-chat"),
    "material-files": (1, "files", "files", "home-files"),
}


@dataclass(frozen=True)
class Matched:
    position: int
    program: str
    poll: bool = False

    def __str__(self):
        group = "poll" if self.poll else "matched"
        return f"{group}-{self.position:02}-{self.program}"


def matched_boots():
    # Each program occupies each position in a triplet equally often.
    orders = list(itertools.permutations(PROGRAMS)) * 2
    return [Matched(i, name) for i, name in enumerate(itertools.chain(*orders), 1)]


def with_poll_controls():
    # Same boot image and hardware. Alternate which member of each
    # Accelerometer pair runs first without changing the three-way series.
    poll_first = True
    for trial in matched_boots():
        if trial.program != "accelerometer":
            yield trial
            continue
        control = Matched(trial.position, trial.program, poll=True)
        yield from ((control, trial) if poll_first else (trial, control))
        poll_first = not poll_first


def selected(trial):
    if isinstance(trial, Matched):
        return trial.program
    if trial in ("fastchat", "home"):
        return trial
    if trial in ("material-files", "no-storage", "files-no-display"):
        return "material-files"
    return "accelerometer"


# The same ramdisk, kernel, input sequence and clock boundaries in the first 25 frames.
# Pairing the two controls separates copy policy from hidden page retention.
DISPLAY_PROBES = {
    "full-keep": (True, "keep"), "bands-drop": (False, "drop"),
    "bands-keep": (False, "keep"), "full-drop": (True, "drop"),
    "bands-idle": (False, "idle"),
}


def boot(kernel, trial):
    profile = scope(trial)
    first = profile["first_program"]
    absent = profile["sensor"] == "absent"
    headless = profile["display"] == "absent"
    path = Path(f"replay-{trial}.log" if isinstance(trial, int) else f"{trial}.log")
    path.unlink(missing_ok=True)
    serial = "console=ttyAMA0 rdinit=/init panic=1"
    serial += " loglevel=7" if trial == "late-sensor" else " loglevel=4"
    serial += " cheap.first=" + first + " cheap.files=vda"
    if isinstance(trial, Matched) and trial.poll:
        serial += " test.poll_display"
    if trial in DISPLAY_PROBES:
        full, policy = DISPLAY_PROBES[trial]
        serial += " test.display" + (" test.full" if full else "")
        if policy != "idle":
            serial += " test." + policy
    if absent:
        serial += " test.no_accelerometer"
    elif trial == "late-sensor":
        serial += " test.late_accelerometer"
    args = ["qemu-system-arm", "-M", "virt", "-cpu", "cortex-a15", "-m", "256M",
            "-nic", "none", "-no-reboot", "-nodefaults", "-display", "none",
            "-global", "virtio-mmio.force-legacy=false",
            *([] if headless else ["-device", "virtio-gpu-device,xres=720,yres=1280,edid=off"]),
            "-device", "virtio-tablet-device",
            *([] if profile["storage"] == "absent" else [
                "-drive", "if=none,id=public,file=public.img,format=raw,readonly=on",
                "-device", "virtio-blk-device,drive=public"]),
            "-serial", "file:" + str(path), "-qmp", "stdio",
            "-kernel", kernel, "-initrd", "accelerometer.cpio.gz", "-append", serial]
    start = time.monotonic_ns()
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as vm:
        try:
            command(vm, "qmp_capabilities")
            print("input devices", command(vm, "query-mice"))
            if trial in DISPLAY_PROBES:
                exercise_display(vm, path, policy)
                result = None
            elif first == "home":
                exercise_picker(vm, path)
                result = None
            elif isinstance(trial, Matched):
                result = verify_matched(vm, path, trial, start)
            elif first != "accelerometer":
                verify_selected(vm, path, trial)
                result = None
            elif headless or absent:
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
                print(path.read_text(errors="replace")[-9000:])
    # Recheck the complete trace, including any events after the last poll.
    serial = log(path)
    if not headless and serial.count("accel display_open_ns ") != 1:
        raise RuntimeError("expected exactly one KMS acquisition")
    if isinstance(trial, Matched):
        result.update(matched_times(serial, first, swiped=True))
        if first == "accelerometer":
            result.update(first_frame_times(serial, trial.poll))
    elif trial in DISPLAY_PROBES:
        display_costs(serial, full, policy)
    elif first == "home":
        validate_picker(serial, opened=True)
    elif first != "accelerometer":
        validate_selected(serial, trial)
    elif headless or absent:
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


def events(serial):
    # The host can see only a prefix of the last serial write. Do not use
    # an unfinished timestamp (or pid) as evidence of device readiness.
    return [(key, int(value)) for key, value in
            re.findall(r"\baccel (\w+) ([0-9]+)\r?\n", serial)]


def control_ready(serial, trial):
    # The guest emits first-frame markers only after a successful
    # presentation. Neither missing-device case can have even one of them.
    forbidden = {"buffers_ns", "sample_ns", "drawn_ns", "wake_seen",
                 "first_commit_ns", "expired_ns", "recovered_ns"}
    if trial == "no-display":
        required = ("missing_screen", "unshown_sample_ns")
        forbidden.update(("missing_sensor", "waiting_for_sample_ns", "display_open_ns",
                          "home_commit_ns", "files_commit_ns", "files_wait_commit_ns",
                          "chat_commit_ns", "pending_clear_ns"))
    else:
        required = ("missing_sensor", "waiting_for_sample_ns", "input_ready_ns")
        forbidden.add("unshown_sample_ns")
    fields = events(serial)
    for event, _ in fields:
        if event in forbidden:
            raise RuntimeError(f"{trial}: unexpected {event}")
    times = dict(fields)
    return all(times.get(event, 0) > 0 for event in required)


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


def validate_selected(serial, trial, *, polling=False):
    chat = trial == "fastchat"
    fields = events(serial)
    times = {}
    # Launch and storage readiness happen once. Subsequent gestures may
    # legitimately produce more frames. Check ordering on the first one.
    for key, value in fields:
        if key in times and key in {"first_page", "pid1_ns", "chat_ns", "files_ns",
                                   "files_ready_ns", "display_open_ns"}:
            raise RuntimeError(f"{trial}: duplicate {key}")
        times.setdefault(key, value)
    pid = "chat_pid" if chat else "files_pid"
    started = "chat_ns" if chat else "files_ns"
    required = {"pid1_ns", "first_page", "input_ready_ns", pid, started}
    forbidden = {"app_ns", "app_pid", "sample_ns", "drawn_ns", "wake_seen", "first_commit_ns", "missing_sensor",
                 "waiting_for_sample_ns", "unshown_sample_ns", "buffers_ns"}
    if chat:
        forbidden.update(("files_ns", "files_ready_ns", "storage_wait_ns",
                          "files_commit_ns", "files_wait_commit_ns"))
    else:
        forbidden.update(("chat_ns", "chat_commit_ns"))
    if polling or trial not in ("fastchat", "no-storage"):
        forbidden.update(("home_ns", "home_commit_ns"))
    if trial == "files-no-display":
        required.update(("files_ready_ns", "missing_screen"))
        forbidden.update(("files_commit_ns", "files_wait_commit_ns", "display_open_ns",
                          "pending_clear_ns"))
    elif trial == "no-storage":
        required.update(("display_open_ns", "storage_wait_ns", "files_wait_commit_ns"))
        forbidden.update(("files_ready_ns", "files_commit_ns"))
    elif chat:
        required.update(("display_open_ns", "chat_commit_ns"))
    else:
        required.update(("display_open_ns", "files_ready_ns", "files_commit_ns"))
    if forbidden.intersection(times):
        raise RuntimeError(f"{trial}: unexpected {sorted(forbidden.intersection(times))}")
    if polling and not required.issubset(times):
        return False
    if (times.get("first_page") != (2 if chat else 1)
            or any(times.get(key, 0) <= 0 for key in required)
            or times[pid] <= 1 or sum(k.endswith("_pid") for k, _ in fields) != 1
            or min(times[started], times["input_ready_ns"]) < times["pid1_ns"]):
        raise RuntimeError(f"{trial}: bad launch trace {fields}")
    for event in ("storage_wait_ns", "files_ready_ns"):
        if event in times and times[event] < times[started]:
            raise RuntimeError(f"{trial}: {event} before launch")
    for commit, ready in (("files_commit_ns", "files_ready_ns"),
                          ("files_wait_commit_ns", "storage_wait_ns"),
                          ("chat_commit_ns", "chat_ns")):
        if commit in times and (ready not in times or times[commit] < times[ready]
                                or times[commit] < times["display_open_ns"]):
            raise RuntimeError(f"{trial}: premature {commit}")
    return True


def verifier(vm, path, trial, contact="left"):
    def verify(view, *touch):
        if touch:
            gesture(vm, *touch, contact=contact)
        expected = Path(view + ".ppm").read_bytes()
        output = Path("guest-" + view + ".ppm")
        deadline = time.monotonic() + 3
        while time.monotonic() < deadline:
            log(path)
            command(vm, "screendump", filename=str(output.resolve()))
            if output.read_bytes() == expected:
                observed = time.monotonic_ns()
                print("Verified", trial, view)
                return observed
            time.sleep(.02)
        raise RuntimeError(f"{trial}: missing {view}")

    return verify


def matched_times(serial, program, *, swiped):
    page, prefix, _, _ = PROGRAMS[program]
    start, pid = prefix + "_ns", prefix + "_pid"
    commit = "first_commit_ns" if prefix == "app" else prefix + "_commit_ns"
    required = {"first_page", "pid1_ns", "input_ready_ns", "display_open_ns", start, pid, commit}
    activity = {
        "app": {"app_ns", "app_pid", "buffers_ns", "sample_ns", "first_commit_ns",
                "unshown_sample_ns", "waiting_for_sample_ns", "missing_sensor", "drawn_ns", "wake_seen"},
        "chat": {"chat_ns", "chat_pid", "chat_commit_ns"},
        "files": {"files_ns", "files_pid", "files_ready_ns", "files_commit_ns",
                  "storage_wait_ns", "files_wait_commit_ns"},
    }
    forbidden = set().union(*(keys for name, keys in activity.items() if name != prefix))
    if prefix == "app":
        required.update(("buffers_ns", "sample_ns"))
    elif prefix == "files":
        required.add("files_ready_ns")
    home = {"home_swipe_ns", "home_ns", "home_commit_ns"}
    if swiped:
        required.update(home)
    else:
        forbidden.update(home)
    fields = events(serial)
    times = {}
    unique = required | {"storage_wait_ns", "files_wait_commit_ns"}
    for key, value in fields:
        if key in forbidden or (key in times and key in unique):
            raise RuntimeError(f"{program}: unexpected or repeated {key}")
        times[key] = value
    if (not required.issubset(times) or times["first_page"] != page or times[pid] <= 1
            or times["pid1_ns"] <= 0):
        raise RuntimeError(f"{program}: bad launch {fields}")
    origin = times["pid1_ns"]
    frame = times[commit]
    ready = max(frame, times["input_ready_ns"])
    if (not origin <= times[start] <= frame or not origin <= times["display_open_ns"] <= frame
            or times["input_ready_ns"] < origin
            or (prefix == "files" and not times[start] <= times["files_ready_ns"] <= frame)
            or (prefix == "app" and not max(times[start], times["display_open_ns"])
                <= times["buffers_ns"] <= times["sample_ns"] <= frame)):
        raise RuntimeError(f"{program}: out-of-order frame {fields}")
    if "storage_wait_ns" in times and not times[start] <= times["storage_wait_ns"] <= times["files_ready_ns"]:
        raise RuntimeError(f"{program}: invalid storage wait {fields}")
    if "files_wait_commit_ns" in times and (
            "storage_wait_ns" not in times or not max(times["storage_wait_ns"], times["display_open_ns"])
            <= times["files_wait_commit_ns"] <= times["files_ready_ns"]):
        raise RuntimeError(f"{program}: invalid waiting frame {fields}")
    if not swiped:
        return
    if not ready <= times["home_swipe_ns"] <= times["home_ns"] <= times["home_commit_ns"]:
        raise RuntimeError(f"{program}: out-of-order swipe {fields}")
    return dict(guest_pid1_to_app_ns=times[start] - origin,
                guest_pid1_to_display_open_ns=times["display_open_ns"] - origin,
                guest_pid1_to_input_ns=times["input_ready_ns"] - origin,
                guest_pid1_to_commit_ns=frame - origin,
                guest_pid1_to_frame_and_input_ns=ready - origin,
                guest_swipe_to_home_commit_ns=times["home_commit_ns"] - times["home_swipe_ns"])


def first_frame_times(serial, poll):
    # Only the QEMU fixture timestamps the sample at read time. A real
    # board's most recent valid acquisition may predate display readiness.
    needed = ("display_open_ns", "buffers_ns", "sample_ns", "drawn_ns", "first_commit_ns")
    values = {}
    for key, value in events(serial):
        if key in needed or key == "wake_seen":
            if key in values:
                raise RuntimeError(f"repeated {key}")
            values[key] = value
    if not set(needed).issubset(values) or values.get("wake_seen") not in (0, 1):
        raise RuntimeError(f"missing first frame evidence {values}")
    stamps = [values[key] for key in needed]
    # The renderer must still have a fresh sample when drawing ends.
    # A later KMS acknowledgment can legitimately fall outside this limit.
    if (stamps[0] <= 0 or stamps != sorted(stamps) or (poll and values["wake_seen"])
            or values["drawn_ns"] - values["sample_ns"] >= 100_000_000):
        raise RuntimeError(f"invalid first frame evidence {values}")
    durations = [end - start for start, end in zip(stamps, stamps[1:])]
    return dict(zip(PHASE_COLUMNS, durations, strict=True), wake_seen=values["wake_seen"])


def verify_matched(vm, path, trial, launch):
    def wait_for(*keys):
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline and vm.poll() is None:
            if set(keys).issubset(dict(events(log(path)))):
                return
            time.sleep(.005)
        raise RuntimeError(f"{trial}: incomplete markers {keys}")

    _, prefix, view, card = PROGRAMS[trial.program]
    verify = verifier(vm, path, trial)
    wait_for("input_ready_ns", "first_commit_ns" if prefix == "app" else prefix + "_commit_ns")
    observed = verify(view)
    matched_times(log(path), trial.program, swiped=False)
    verify(card, 350, 950, (350, 400))
    # Scanout may already have changed before the child logs its acknowledgment.
    wait_for("home_commit_ns")
    return dict(host_launch_to_verified_ready_pixels_ns=observed - launch)


def validate_picker(serial, opened):
    fields = events(serial)
    keys = [k for k, _ in fields]
    times = dict(fields)
    if (times.get("first_page") != 3 or keys.count("first_page") != 1 or
            keys.count("home_ns") != 1 or "app_ns" in times or "files_ns" in times or
            keys.count("chat_ns") != int(opened) or
            (opened and not 0 < times["home_commit_ns"] <= times["chat_ns"]
             <= times["chat_commit_ns"])):
        raise RuntimeError(f"picker: incorrect program launch {fields}")


def idle_after_commit(fields):
    for key, _ in reversed(fields):
        if key in ("idle_pages", "commit_ns"):
            return key == "idle_pages"
    return False


def display_costs(serial, full, policy):
    fields = events(serial)

    def values(key):
        return [value for event, value in fields if event == key]

    pitches, sizes = values("pitch_bytes"), values("buffer_bytes")
    if (len(pitches) != 2 or len(sizes) != 2 or
            any(p < 2880 or p % 4 or n < 1280*p for p, n in zip(pitches, sizes))):
        raise RuntimeError("invalid KMS allocation trace")
    # Nine poses, then the exact 16 inputs in exercise(). Repeated readings
    # should renew freshness without causing any additional submissions.
    expected = [0]*9 + [3]*3 + [2]*2 + [3]*2 + [1]*6 + [3]*2 + [0]
    copies, durations = values("copy_bytes"), values("copy_ns")
    pages, commits = values("resident_pages"), values("commit_ns")
    if policy == "idle":
        expected += [3, 3, 3, 2]  # restore the existing draft after release
    count = len(expected)
    payload = [3686400]*count
    if not full:
        payload[2:9] = [984960]*7
    if (values("renderer") != expected or copies != payload
            or len(durations) != count or len(commits) != count or min(durations) <= 0
            or commits != sorted(commits) or len(pages) != count or values("mincore_failed")
            or values("new_pages") != [0]*4 or pages[:9] != [901]*9 or not values("idle_pages")
            or values("idle_pages")[-1] != (3604 if policy == "keep" else 904)
            or not idle_after_commit(fields)
            or values("pending_clear_ns") or values("skipped_request")):
        raise RuntimeError(f"unexpected display trace {fields}")
    focus = None
    handoffs = []
    frame_number, released = 0, False
    for key, value in fields:
        if key == "idle_pages" and frame_number == 25 and value == 904 and focus is None:
            released = True
        if key == "commit_ns":
            frame_number += 1
        if key == "focus_ns":
            if focus is not None:
                raise RuntimeError("missing commit before next focus")
            focus = value
        elif key == "commit_ns" and focus is not None:
            handoffs.append(value - focus)
            focus = None
    if policy == "idle" and (not released or pages[9] != 1802):
        raise RuntimeError("expected initial reuse followed by release before restoring draft")
    if len(handoffs) != (15 if policy == "idle" else 11) or focus is not None or min(handoffs) <= 0:
        raise RuntimeError(f"incomplete focus trace {handoffs}")
    print("QEMU switch to commit ns", [handoffs[i] for i in (1, 4, 5, 7, 8, 10)])
    print("QEMU common payload bytes", sum(copies[:25]))
    print("QEMU display pitches", pitches, "sizes", sizes, "copies", len(copies),
          "bytes", sum(copies), "idle pages", values("idle_pages")[-1],
          "pose copy ns", durations[:9])
    return sum(copies)


def exercise_display(vm, path, policy):
    deadline = time.monotonic() + 8
    while True:
        ready = dict(events(log(path)))
        if ready.get("input_ready_ns") and ready.get("first_commit_ns"):
            break
        if time.monotonic() >= deadline or vm.poll() is not None:
            raise RuntimeError("display probe not ready")
        time.sleep(.01)
    verify = verifier(vm, path, "display")
    for pose in ("a1", "flat", "tilted") * 3:
        verify(pose)
    exercise(vm, path)
    def wait_for_idle(count):
        # The scanout may already be visible before the serial markers.
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            fields = events(log(path))
            if sum(k == "resident_pages" for k, _ in fields) >= count and idle_after_commit(fields):
                return
            time.sleep(.01)
        raise RuntimeError("incomplete display trace")

    wait_for_idle(25)
    if policy == "idle":
        verify("home", 350, 950, (350, 400))
        verify("home-files", 600, 500, (100, 500))
        verify("home-chat", 600, 500, (100, 500))
        verify("chat-h", 360, 540)
        wait_for_idle(29)


def exercise_picker(vm, path):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        times = dict(events(log(path)))
        if times.get("home_commit_ns") and times.get("input_ready_ns"):
            break
        time.sleep(.01)
    else:
        raise RuntimeError("picker failed to present or open input")
    verify = verifier(vm, path, "home")
    verify("home")
    validate_picker(log(path), opened=False)
    verify("home-files", 600, 500, (100, 500))
    verify("home-chat", 600, 500, (100, 500))
    validate_picker(log(path), opened=False)
    verify("chat", 360, 540)
    verify("chat-h", 432, 1000)


def verify_selected(vm, path, trial):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        if vm.poll() is not None:
            raise RuntimeError(f"{trial}: guest exited")
        trace = log(path)
        if validate_selected(trace, trial, polling=True):
            break
        time.sleep(.01)
    else:
        raise RuntimeError(f"{trial}: incomplete first-program trace {events(trace)}")
    if trial == "files-no-display":
        return

    verify = verifier(vm, path, trial)
    if trial == "fastchat":
        verify("chat")
        verify("chat-h", 432, 1000)
        verify("chat-hi", 540, 900)
        verify("home-chat", 350, 950, (350, 400))
        verify("chat-hi", 360, 540)
        verify("chat-h", 666, 1100)
    elif trial == "no-storage":
        verify("files-wait")
        verify("home-files", 350, 950, (350, 400))
    else:
        verify("files")
        verify("notes", 360, 266)
        verify("level", 360, 266)


def exercise(vm, path, absent=False):
    verify = verifier(vm, path, "navigation", "touch" if absent else "left")
    if "accel input_ready_ns" not in log(path) or "accel home_ns" in log(path):
        raise RuntimeError("touch missing or Home launched prematurely")
    verify("home", 350, 950, (350, 400))
    verify("home-files", 600, 500, (100, 500))
    verify("home-chat", 600, 500, (100, 500))
    verify("chat", 360, 540)
    verify("chat-h", 432, 1000)
    verify("home-chat", 350, 950, (350, 400))
    verify("home-files", 100, 500, (600, 500))
    verify("files", 360, 540)
    verify("notes", 360, 266)
    verify("level", 360, 266)
    verify("notes", 630, 1225)
    verify("files", 350, 400, (350, 950))
    verify("welcome", 360, 367)
    verify("home-files", 350, 950, (350, 400))
    verify("home", 100, 500, (600, 500))
    if absent:
        previous = log(path).count("accel pending_clear_ns ")
        verify("expired", 360, 540)
        deadline = time.monotonic() + 1
        while sum(k == "pending_clear_ns" for k, _ in events(log(path))) <= previous:
            if time.monotonic() >= deadline:
                raise RuntimeError("missing sensor did not clear Home after switching back")
            time.sleep(.01)
    else:
        verify("tilted", 360, 540)
    serial = log(path)
    if any(serial.count(f"accel {key} ") != 1 for key in ("files_pid", "chat_pid", "app_pid")):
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
    required = ["input_ready_ns", "display_open_ns"]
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
            or not 1 < times["app_pid"] or times["first_page"] != 0
            or any(k in times for k in ("files_ns", "chat_ns", "home_ns"))
            or not values[0] <= times["display_open_ns"] <= values[2]
            or not values[0] <= times["input_ready_ns"]):
        raise RuntimeError(times)
    if check_motion:
        exercise(vm, path)
    ready = max(values[4], times["input_ready_ns"])
    return (first_ns, values[4], values[4] - values[0], values[1] - values[0],
            times["display_open_ns"] - values[0], times["input_ready_ns"] - values[0],
            ready - values[0])


def scope(trial):
    # A recorded vector acquires a new guest timestamp at read time. Neither
    # clock observes either endpoint of the physical power-to-light interval.
    sensor = {"no-sensor": "absent", "late-sensor": "a1-replay-after-1500ms",
              1: "a1-replay+synthetic-motion"}.get(trial, "a1-replay")
    if trial in DISPLAY_PROBES:
        sensor = "a1-replay+alternating-poses"
    if not isinstance(trial, Matched) and selected(trial) != "accelerometer":
        sensor = "absent"
    return dict(execution="full-system", hardware="virtual", evidence="qemu-system",
                boot="arm-virt-direct-linux",
                first_program=selected(trial),
                storage="absent" if trial in ("no-storage", "fastchat", "home") else "virtio-ext2-ro-attached",
                sensor=sensor,
                display="absent" if trial in ("no-display", "files-no-display") else "virtio-gpu",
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


MATCHED_COLUMNS = ("guest_pid1_to_app_ns", "guest_pid1_to_display_open_ns",
                   "guest_pid1_to_input_ns", "guest_pid1_to_commit_ns",
                   "guest_pid1_to_frame_and_input_ns", "guest_swipe_to_home_commit_ns",
                   "host_launch_to_verified_ready_pixels_ns")
PHASE_COLUMNS = ("guest_display_open_to_buffers_ns", "guest_buffers_to_sample_ns",
                 "guest_sample_to_drawn_ns", "guest_drawn_to_ack_ns")


def run(kernel):
    timings = Path("virtual-boot.tsv")
    attempts = Path("boot-attempts.tsv")
    timings.unlink(missing_ok=True)
    attempts.unlink(missing_ok=True)
    make_volume()
    print("QEMU direct Linux boot with replay and virtual display controls.")
    print("A1 power edge, firmware, sensor startup, panel and backlight unmeasured."
          " Physical time and timing error UNKNOWN.")
    rows, records = [], []
    for trial in (*range(1, 11), "no-sensor", "no-display", "late-sensor",
                  "fastchat", "material-files", "files-no-display", "no-storage", "home",
                  *with_poll_controls()):
        record = dict(trial=trial, qemu_result="INCOMPLETE", error="", **scope(trial),
                      **dict.fromkeys(MATCHED_COLUMNS + PHASE_COLUMNS, ""), wake_seen="")
        records.append(record)
        save(attempts, records)
        try:
            row = boot(kernel, trial)
            if isinstance(trial, Matched):
                columns = MATCHED_COLUMNS
                if trial.program == "accelerometer":
                    columns += PHASE_COLUMNS + ("wake_seen",)
                record.update({name: row[name] for name in columns})
        except Exception as error:
            record.update(qemu_result="FAIL", error=" ".join(f"{type(error).__name__}: {error}".split()))
            save(attempts, records)
            raise
        record.update(qemu_result="PASS")
        save(attempts, records)
        print("QEMU", trial, "PASS", record["sensor"], record["display"])
        if isinstance(trial, int):
            rows.append(row)

    # Preserve the original instrument series separately from the matched boots.
    names = ["host_launch_to_verified_pixels_ns", "guest_boot_clock_at_commit_ns",
             "guest_pid1_to_commit_ns", "guest_pid1_to_app_ns",
             "guest_pid1_to_display_open_ns", "guest_pid1_to_input_ns", "guest_pid1_to_all_ns"]
    save(timings, [dict(trial=i, **dict(zip(names, row, strict=True)), **scope(i))
                   for i, row in enumerate(rows, 1)])
    for name, series in zip(names, zip(*rows)):
        print("QEMU only", name, "n", len(series), "min", min(series),
              "median", statistics.median(series), "max", max(series))
    paired = [row for row in records if isinstance(row["trial"], Matched)]
    matched = [row for row in paired if not row["trial"].poll]
    for program in PROGRAMS:
        for name in MATCHED_COLUMNS:
            series = [row[name] for row in matched if row["first_program"] == program]
            print("QEMU matched", program, name, "n", len(series), "min", min(series),
                  "median", statistics.median(series), "max", max(series))
    for poll, method in ((True, "poll"), (False, "notify")):
        group = [r for r in paired if r["first_program"] == "accelerometer" and r["trial"].poll == poll]
        print("QEMU accelerometer", method, "wake_seen", sum(r["wake_seen"] for r in group), "of", len(group))
        for name in ("guest_pid1_to_commit_ns", *PHASE_COLUMNS):
            series = [row[name] for row in group]
            print("QEMU accelerometer", method, name, "n", len(series), "min", min(series),
                  "median", statistics.median(series), "max", max(series))


if __name__ == "__main__":
    run(sys.argv[1])
    # Keep profiling and its serial output out of the ordinary timing series.
    for probe in DISPLAY_PROBES:
        print("QEMU display probe", probe)
        boot(sys.argv[1], probe)
        print("QEMU display probe", probe, "PASS")
