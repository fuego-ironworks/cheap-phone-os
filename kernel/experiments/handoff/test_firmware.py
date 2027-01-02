"""Two-CPU description fixtures only. No phone DTB or firmware runs here."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from firmware import decode, describe


class Firmware(unittest.TestCase):
    nodes = ("cpu@1", "cpu-map", "cpu@0")

    def fixture(self, changes=None, nodes=nodes):
        props = {
            "/psci": {"compatible": b"arm,psci-1.0\0arm,psci-0.2\0arm,psci\0",
                      "method": b"hvc\0"},
            "/cpus": {"#address-cells": (1).to_bytes(4, "big"), "#size-cells": bytes(4)},
        }
        for index in range(2):
            props[f"/cpus/cpu@{index}"] = {
                "device_type": b"cpu\0", "enable-method": b"psci\0",
                "reg": index.to_bytes(4, "big")}
        for node, values in (changes or {}).items():
            props[node].update(values)
        return decode(nodes, lambda node, key: props.get(node, {}).get(key))

    def test_affinity_from_reg(self):
        self.assertEqual(self.fixture(), ("hvc", 1))
        self.assertEqual(self.fixture({
            "/psci": {"method": b"smc\0", "compatible": b"arm,psci-0.2\0"},
            "/cpus": {"#address-cells": (2).to_bytes(4, "big")},
            "/cpus/cpu@0": {"reg": bytes(8)},
            "/cpus/cpu@1": {"reg": (0x100).to_bytes(8, "big"), "status": b"okay\0"}
        }), ("smc", 0x100))

    def test_reject(self):
        for nodes in [[], ["cpu@0"], ["cpu@0", "cpu@0"], [*self.nodes, "cpu@2"]]:
            with self.subTest(nodes=nodes), self.assertRaises(ValueError):
                self.fixture(nodes=nodes)
        for node, key, value in [
                ("/psci", "compatible", b"arm,psci\0"), ("/psci", "method", None),
                ("/psci", "method", b"hvc\0smc\0"), ("/psci", "status", b"disabled\0"),
                ("/cpus", "#size-cells", None), ("/cpus", "#address-cells", bytes(4)),
                ("/cpus/cpu@0", "reg", bytes.fromhex("00000002")),
                ("/cpus/cpu@1", "reg", bytes(4)), ("/cpus/cpu@1", "reg", b"\1"),
                ("/cpus/cpu@1", "reg", bytes.fromhex("80000001")),
                ("/cpus/cpu@1", "enable-method", b"spin-table\0"),
                ("/cpus/cpu@1", "device_type", None), ("/cpus/cpu@1", "status", b"disabled\0")]:
            with self.subTest(node=node, key=key, value=value), self.assertRaises(ValueError):
                self.fixture({node: {key: value}})

    @unittest.skipUnless(shutil.which("dtc"), "needs device-tree-compiler")
    def test_dtb(self):
        dts = b"""/dts-v1/;
        / {
            psci { compatible = "arm,psci-0.2"; method = "smc"; };
            cpus {
                #address-cells = <1>; #size-cells = <0>;
                cpu@0 { device_type = "cpu"; enable-method = "psci"; reg = <0>; };
                cpu@100 { device_type = "cpu"; enable-method = "psci"; reg = <0x100>; };
            };
        };"""
        with tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parents[3] / "_") as tmp:
            tree = Path(tmp) / "pair.dtb"
            subprocess.run(["dtc", "-I", "dts", "-O", "dtb", "-o", tree], input=dts, check=True)
            self.assertEqual(describe(tree), ("smc", 0x100))


if __name__ == "__main__":
    unittest.main()
