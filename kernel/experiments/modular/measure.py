"""Compare the same virtual ARM input module with and without a startup wait."""
from pathlib import Path
from statistics import median
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "instruments/accelerometer"))
import boot_test as fixture


def validate(serial, program, parallel, delay, *, missing=False):
    events = fixture.events(serial)
    times = dict(events)
    for key, expected in (("overlap", parallel), ("delay_ms", delay),
                          ("first_page", fixture.PROGRAMS[program][0])):
        if [v for k, v in events if k == key] != [expected]:
            raise ValueError(f"wrong or repeated {key}")
    if "worker_failed" in serial:
        raise ValueError("serial loader failed")

    def one(name):
        values = [v for k, v in events if k == name]
        if len(values) != 1 or values[0] <= 0:
            raise ValueError(f"{name} absent, repeated or invalid")
        return values[0]

    origin, worker, load = map(one, ("pid1_ns", "worker_ns", "load_ns"))
    if not origin <= worker <= load - delay * 1_000_000:
        raise ValueError("preload delay shortened")
    if missing:
        if (one("module_errno") != 2 or "input_ready_ns" in times or "loaded_ns" in times
                or "home_ns" in times or one("chat_commit_ns") < one("display_open_ns")):
            raise ValueError("expected ENOENT, one display and no usable input")
        return {}
    if "module_errno" in serial:
        raise ValueError("unexpected module error")
    loaded = one("loaded_ns")
    if (load > loaded or load > one("input_ready_ns") or
            (not parallel and loaded > one(fixture.PROGRAMS[program][1] + "_ns"))):
        raise ValueError("impossible module order")
    data = fixture.matched_times(serial, program, swiped=True)
    return dict(guest_worker_to_load_ns=load-worker, guest_finit_module_ns=loaded-load,
                guest_pid1_to_swipe_ns=one("home_swipe_ns")-origin, **data)


def trial(kernel, program, index, parallel, delay, *, missing=False):
    name = f"{index:02}-{program}-{parallel}-{delay}" if not missing else "missing"
    path = Path(name + ".log")
    path.unlink(missing_ok=True)
    image = "missing.cpio" if missing else "module.cpio"
    args = ["qemu-system-arm", "-M", "virt", "-cpu", "cortex-a15", "-m", "256M",
            "-nic", "none", "-no-reboot", "-nodefaults", "-display", "none",
            "-global", "virtio-mmio.force-legacy=false",
            "-device", "virtio-gpu-device,xres=720,yres=1280,edid=off",
            "-device", "virtio-tablet-device",
            "-drive", "if=none,id=public,file=public.img,format=raw,readonly=on",
            "-device", "virtio-blk-device,drive=public",
            "-serial", "file:" + str(path), "-qmp", "stdio",
            "-kernel", kernel, "-initrd", image, "-append",
            f"console=ttyAMA0 rdinit=/init panic=1 loglevel=4 cheap.first={program} "
            f"cheap.files=vda input.overlap={parallel} input.delay={delay}"]
    _, prefix, view, card = fixture.PROGRAMS[program]
    commit = "first_commit_ns" if prefix == "app" else prefix + "_commit_ns"
    launch = time.monotonic_ns()
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as vm:
        def wait_for(*keys):
            end = time.monotonic() + 7
            while vm.poll() is None and time.monotonic() < end:
                times = dict(fixture.events(fixture.log(path)))
                if "module_errno" in times and not missing:
                    raise RuntimeError(f"{name} module errno {times['module_errno']}")
                if set(keys) <= times.keys():
                    return
                time.sleep(.004)
            raise RuntimeError(f"{name} timed out waiting for {keys}")

        try:
            fixture.command(vm, "qmp_capabilities")
            verify = fixture.verifier(vm, path, name)
            wait_for(commit)
            first = verify(view)
            if missing:
                wait_for("module_errno")
            else:
                wait_for("loaded_ns", "input_ready_ns")
                fixture.matched_times(fixture.log(path), program, swiped=False)
                swipe = time.monotonic_ns()
                home = verify(card, 350, 950, (350, 400))
                wait_for("home_commit_ns")
            if vm.poll() is not None:
                raise RuntimeError(f"{name} exited early")
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=2)
            except subprocess.TimeoutExpired:
                vm.kill()
            if path.exists():
                print(path.read_text(errors="replace")[-1800:])
    data = validate(fixture.log(path), program, parallel, delay, missing=missing)
    if not missing:
        data.update(host_launch_to_pixels_ns=first-launch, host_swipe_to_pixels_ns=home-swipe)
    return data


def run(kernel):
    fixture.make_volume()
    path = Path("modular.tsv")
    path.unlink(missing_ok=True)
    trial(kernel, "fastchat", 0, 1, 0, missing=True)
    print("PASS missing module: FastChat frame, ENOENT, no input claim")
    rows = []
    # Reverse pair order each round. No timing threshold is a correctness gate.
    for i in range(4):
        for program in fixture.PROGRAMS:
            for delay in (0, 210):
                for parallel in (i % 2, 1 - i % 2):
                    data = trial(kernel, program, i, parallel, delay)
                    rows.append(dict(execution="QEMU-virt", first=program, round=i,
                                     overlap=parallel, synthetic_delay_ms=delay,
                                     physical_a1="UNKNOWN", **data))
                    fixture.save(path, rows)
    print("QEMU only, guest ms from PID 1. Median of 4. Physical A1 UNKNOWN.")
    print("program delay_ms overlap commit input both swipe_to_Home")
    for program in fixture.PROGRAMS:
        for delay in (0, 210):
            for parallel in (0, 1):
                group = [r for r in rows if (r["first"], r["synthetic_delay_ms"], r["overlap"])
                         == (program, delay, parallel)]
                print(program, delay, parallel,
                      *(round(median(r[k] for r in group) / 1e6, 3)
                        for k in ("guest_pid1_to_commit_ns", "guest_pid1_to_input_ns",
                                  "guest_pid1_to_frame_and_input_ns",
                                  "guest_swipe_to_home_commit_ns")))


if __name__ == "__main__":
    run(sys.argv[1])
