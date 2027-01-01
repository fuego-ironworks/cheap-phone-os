# Same virtual display across Linux entry

Run the [workflow](../../../.github/workflows/instrument-handoff.yml) to
repeat the [freestanding replay](../prelinux/README.md) and enter a real
ARM Linux 5.15.149 zImage on the same virtual CPU. It repeats the chain for
each of Accelerometer, FastChat and Material Files. No physical board or
Android bootloader participates. No boot image is built for a phone.

QEMU loads the ELF, kernel, device tree and initramfs into separate regions.
Only the ELF starts. At each UART checkpoint the host checks all 720 × 1280
virtual pixels against the existing references. The final checkpoint blanks
the stale reading. The ARM code then branches to Linux with the device tree.
Linux takes over the same RAM framebuffer using simplefb. PID 1 verifies the
address, geometry and pixel layout before publishing. A fresh capture must
match the selected program. The Linux test sensor timestamps its own replay.
Neither clock nor sample is carried over from the early program.

| QEMU virt address | Purpose |
| --- | --- |
| 0x40000000–0x47ffffff | RAM available to Linux after the handoff |
| 0x41000000 | Pre-Linux ELF, private buffers and stack, disposable at branch |
| 0x42000000 | ARM zImage |
| 0x46000000 | Linux initramfs |
| 0x47000000 | Modified QEMU device tree |
| 0x4e000000 | Fixed XRGB8888 scanout, outside Linux allocatable memory |

The Linux test uses a temporary simplefb adapter in place of the normal
DRM/KMS backend. It copies whole frames and may tear. There is an intentional
blank interval across startup, with no guarantee of an uninterrupted reading.
The experiment checks ownership, ordering and pixel values. Host synchronization
and simulated time make it unsuitable for power-on latency measurements.
The phone still requires its own sensor interface, display setup, memory map,
clock and verified device tree.
