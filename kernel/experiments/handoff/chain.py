"""One QEMU machine. Same physical RAMFB address on both sides of Linux entry."""
from pathlib import Path
import socket
import struct
import subprocess
import sys
import time

root = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(root / "kernel/experiments/prelinux"), str(root / "instruments/accelerometer")]
import check_display as early
import boot_test as guest
from firmware import describe


def layout(args, kernel, program, *, overlap=None, flip=False, conduit=None):
    tree = Path("virt.dtb")
    tree.unlink(missing_ok=True)
    subprocess.run([*args, "-machine", "dumpdtb=virt.dtb"], check=True, timeout=5)
    # QEMU may pad dumpdtb to 1 MiB or more. Bound the edited tree
    # against the actual 16 MiB gap above its load address.
    print("QEMU padded DTB bytes", tree.stat().st_size)
    ramdisk = Path("overlap.cpio" if overlap else "handoff.cpio")
    extra = ""
    if overlap:
        if overlap not in ("change", "drop", "late", "park"):
            raise ValueError(overlap)
        method, target = describe(tree)
        if (method, target) != (conduit, 1):
            raise RuntimeError(f"unexpected virt PSCI configuration: {method} {target:#x}")
        plan = Path("worker.bin")
        plan.write_bytes(struct.pack("<4sIII", b"CPC1", method == "smc", target, overlap == "park"))
        args.extend(["-device", f"loader,file={plan},addr=0x48000000,force-raw=on"])
        # Keep the real CPU map. Only the boot CPU may enter Linux until
        # PID 1 takes the display and the early worker powers down.
        extra = " maxcpus=1 test.overlap=" + ("drop" if overlap == "drop" else "change")
        if overlap in ("late", "drop"):
            extra += " test.late_accelerometer"
    if ramdisk.stat().st_size >= 0x1000000 or not 0 < kernel.stat().st_size < 0x4000000:
        raise RuntimeError("payload exceeds its assigned region")

    def put(node, key, kind, *values):
        subprocess.run(["fdtput", "-t", kind, tree, node, key, *map(str, values)], check=True)

    # Linux can allocate only the bottom 128 MiB of this 256 MiB VM.
    # The sole display is at +224 MiB. No framebuffer console or second GPU.
    put("/memory@40000000", "reg", "x", 0, "40000000", 0, "8000000")
    put("/chosen", "bootargs", "s", "console=ttyAMA0 rdinit=/init panic=1 earlycon=pl011,0x09000000 loglevel=7 "
        f"cheap.first={program} cheap.files=vda{extra}")
    put("/chosen", "linux,initrd-start", "x", "46000000")
    put("/chosen", "linux,initrd-end", "x", f"{0x46000000+ramdisk.stat().st_size:x}")
    node = "/framebuffer@4e000000"
    subprocess.run(["fdtput", "-c", tree, node], check=True)
    put(node, "compatible", "s", "simple-framebuffer")
    put(node, "reg", "x", 0, "4e000000", 0, f"{720*1280*4 + (4096 if overlap else 0):x}")
    for name, value in (("width", 720), ("height", 1280), ("stride", 2880)):
        put(node, name, "u", value)
    put(node, "format", "s", "x8r8g8b8")
    if not 0 < tree.stat().st_size <= 0x1000000:
        raise RuntimeError(f"device tree exceeds Linux RAM: {tree.stat().st_size}")
    for address, payload in (("42000000", kernel), ("46000000", ramdisk), ("47000000", tree)):
        args.extend(["-device", f"loader,file={payload},addr=0x{address},force-raw=on"])
    elf = "flip.elf" if flip else "overlap.elf" if overlap else "first.elf"
    args.extend(["-device", f"loader,file={elf},cpu-num=0"])


def machine():
    return ["qemu-system-arm", "-machine", "virt", "-cpu", "cortex-a15",
            "-m", "256M", "-nodefaults", "-display", "none", "-nic", "none",
            "-no-reboot", "-device", "ramfb", "-global", "virtio-mmio.force-legacy=false",
            "-device", "virtio-tablet-device",
            "-drive", "if=none,id=public,file=public.img,format=raw,readonly=on",
            "-device", "virtio-blk-device,drive=public"]


def boot(kernel, program):
    endpoint = Path("monitor.sock")
    endpoint.unlink(missing_ok=True)
    args = machine()
    layout(args, kernel, program)
    args.extend(["-serial", "stdio", "-qmp", f"unix:{endpoint},server=on,wait=off"])
    print("ARM bare metal first, then Linux", program)
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            with socket.socket(socket.AF_UNIX) as sock:
                if not vm.stdout.peek(1):
                    raise RuntimeError("early program stopped")
                sock.connect(str(endpoint))
                with sock.makefile("rwb", buffering=0) as stream:
                    early.command(stream, "qmp_capabilities")

                    def pixels(name):
                        path = Path(f"{program}-{name}.ppm")
                        path.unlink(missing_ok=True)
                        early.command(stream, "screendump", filename=str(path.resolve()))
                        return path.read_bytes()

                    def capture(phase):
                        marker = vm.stdout.readline().strip()
                        if marker != phase.encode():
                            raise RuntimeError(f"{phase}: unexpected output {marker!r}")
                        result = pixels(phase)
                        vm.stdin.write(b"n")
                        vm.stdin.flush()
                        return result

                    early.verify(capture)
                    page, prefix, view, _ = guest.PROGRAMS[program]
                    marker = "first_commit_ns" if prefix == "app" else prefix + "_commit_ns"
                    log = Path(program + ".log")
                    log.write_bytes(b"")
                    with log.open("ab", buffering=0) as out:
                        while True:
                            line = vm.stdout.readline()
                            if not line:
                                raise RuntimeError("Linux failed to start")
                            out.write(line)
                            print(line.decode(errors="replace").strip())
                            events = guest.events(guest.log(log))
                            times = dict(events)
                            if marker in times:
                                break
                    if (times.get("first_page") != page or
                            not 0 < times["pid1_ns"] <= times["display_open_ns"] <= times[marker] or
                            sum(key == "display_open_ns" for key, _ in events) != 1 or
                            (program == "accelerometer" and
                             not times["pid1_ns"] < times["sample_ns"] <= times[marker])):
                        raise RuntimeError(f"bad Linux trace {events}")
                    expected = Path(view + ".ppm").read_bytes()
                    for _ in range(40):
                        if pixels("linux") == expected:
                            break
                        time.sleep(.01)
                    else:
                        raise RuntimeError("Linux did not take over the same display")
                    print("PASS, same virtual framebuffer through Linux entry:", program)
                    early.command(stream, "quit")
        finally:
            if vm.poll() is None:
                vm.terminate()
            try:
                vm.wait(timeout=3)
            except subprocess.TimeoutExpired:
                vm.kill()
            endpoint.unlink(missing_ok=True)


if __name__ == "__main__":
    guest.make_volume()
    for first in guest.PROGRAMS:
        boot(Path(sys.argv[1]).resolve(), first)
