"""Check six display states. Run from _/out/prelinux with a bounded timeout."""
import hashlib
import json
from pathlib import Path
import socket
import subprocess
import sys


def verify(capture):
    phases = ("missing", "a1", "flat", "expired", "tilted", "stopped")
    hashes = set()
    for phase in phases:
        reference = phase if phase not in ("missing", "stopped") else "expired"
        target = Path(reference + ".ppm").read_bytes()
        if reference == "expired" and target != b"P6\n720 1280\n255\n" + b"\x18" * (720 * 1280 * 3):
            raise RuntimeError("invalid blank reference")
        actual = capture(phase)
        if actual != target:
            raise RuntimeError(f"{phase}: pixels differ from independent host sequence")
        digest = hashlib.sha256(actual).hexdigest()
        hashes.add(digest)
        print(phase, digest, flush=True)
    if len(hashes) != 4:
        raise RuntimeError("expected three distinct readings plus blank")


def command(stream, name, **arguments):
    stream.write(json.dumps({"execute": name, "arguments": arguments}).encode() + b"\n")
    while True:
        reply = json.loads(stream.readline())
        if "error" in reply:
            raise RuntimeError(reply)
        if "return" in reply:
            return


def run():
    endpoint = Path("monitor.sock")
    endpoint.unlink(missing_ok=True)
    args = ["qemu-system-arm", "-machine", "virt", "-cpu", "cortex-a15",
            "-m", "128M", "-nodefaults", "-display", "none", "-nic", "none",
            "-serial", "stdio", "-qmp", f"unix:{endpoint},server=on,wait=off",
            "-device", "ramfb", "-device", "loader,file=prelinux.elf,cpu-num=0"]
    with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as vm:
        try:
            with socket.socket(socket.AF_UNIX) as connection:
                # The guest waits at each frame until this test acknowledges it.
                if vm.stdout.peek(1) == b"":
                    raise RuntimeError("QEMU exited without a checkpoint")
                connection.connect(str(endpoint))
                with connection.makefile("rwb", buffering=0) as stream:
                    command(stream, "qmp_capabilities")

                    def capture(phase):
                        marker = vm.stdout.readline().strip()
                        if marker != phase.encode():
                            raise RuntimeError(f"{phase}: unexpected guest output {marker!r}")
                        path = Path(f"virt-{phase}.ppm")
                        path.unlink(missing_ok=True)
                        command(stream, "screendump", filename=str(path.resolve()))
                        pixels = path.read_bytes()
                        vm.stdin.write(b"n")
                        vm.stdin.flush()
                        return pixels

                    verify(capture)
                    command(stream, "quit")
        finally:
            if vm.poll() is None:
                vm.terminate()
            try:
                vm.wait(timeout=3)
            except subprocess.TimeoutExpired:
                vm.kill()
            endpoint.unlink(missing_ok=True)


if __name__ == "__main__":
    if sys.argv[1:] == ["--host"]:
        verify(lambda phase: Path(f"host-{phase}.ppm").read_bytes())
    else:
        run()
