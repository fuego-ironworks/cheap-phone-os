"""Read the two-core QEMU virt description before any Linux-only edits."""
import subprocess


def describe(tree):
    nodes = subprocess.check_output(["fdtget", "-l", tree, "/cpus"], text=True)

    def read(node, key):
        # Preserve NUL boundaries in string lists and the exact width of reg.
        data = subprocess.check_output(
            ["fdtget", "-t", "bu", "-d", "absent", tree, node, key], text=True)
        return None if data.strip() == "absent" else bytes(map(int, data.split()))

    return decode(nodes.splitlines(), read)


def decode(nodes, read):
    for node in ("/", "/cpus", "/psci"):
        if read(node, "status") not in (None, b"ok\0", b"okay\0"):
            raise ValueError(f"disabled {node}")
    compatible = read("/psci", "compatible") or b""
    supported = {b"arm,psci-0.2", b"arm,psci-1.0"}
    if not compatible.endswith(b"\0") or supported.isdisjoint(compatible.split(b"\0")):
        raise ValueError("PSCI 0.2+ required")
    method = read("/psci", "method")
    if method not in (b"hvc\0", b"smc\0"):
        raise ValueError("missing or unsupported PSCI method")
    width = {b"\0\0\0\1": 4, b"\0\0\0\2": 8}.get(read("/cpus", "#address-cells"))
    if not width or read("/cpus", "#size-cells") != bytes(4):
        raise ValueError("invalid CPU cell counts")
    # QEMU names CPU nodes by index. Only reg gives the PSCI target.
    cpus = [name for name in nodes if name != "cpu-map"]
    if len(cpus) != 2 or cpus.count("cpu@0") != 1:
        raise ValueError("expected a boot CPU and one worker")

    def affinity(name):
        node = "/cpus/" + name
        if (not name.startswith("cpu@") or read(node, "device_type") != b"cpu\0" or
                read(node, "enable-method") != b"psci\0" or
                read(node, "status") not in (None, b"ok\0", b"okay\0")):
            raise ValueError(f"unavailable PSCI CPU {node}")
        reg = read(node, "reg") or b""
        if len(reg) != width or int.from_bytes(reg, "big") > 0xffffff:
            raise ValueError(f"invalid ARM32 CPU affinity at {node}")
        return int.from_bytes(reg, "big")

    cpus.remove("cpu@0")
    worker = affinity(cpus[0])
    if affinity("cpu@0") != 0 or not worker:
        raise ValueError("expected boot affinity zero and a distinct worker")
    return method[:-1].decode("ascii"), worker
