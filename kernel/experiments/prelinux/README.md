# Run the instrument before Linux

This is a freestanding ARM32 program for QEMU `virt`. The generic loader starts
the ELF entry point directly. No Linux image, initramfs, system calls, libc,
Android services or display server participate. The ARM compiler supplies
arithmetic routines via libgcc. This is **not a phone boot image**.

## What runs

1. `start.S` sets a private stack, enables VFP and clears zero-initialized memory.
2. `replay.c` supplies calibrated ACC1 samples and a deterministic clock to
   [the existing freshness logic](../../../instruments/accelerometer/live.c)
   and [the same instrument renderer](../../../instruments/accelerometer/instrument.c).
   The first pose comes from the [rounded stock A1 reading](https://github.com/Ashtray-Archer/utilities-android-phone-user/issues/43#issuecomment-5712003611).
   Flat, tilted, invalid records and dropouts are test inputs.
3. `virt.c` locates `etc/ramfb` via [QEMU fw_cfg](https://www.qemu.org/docs/master/specs/fw_cfg.html)
   and publishes the address of the finished XRGB8888 buffer using DMA.
   The two 720 × 1280 buffers reserve 7,372,800 bytes in RAM. There is
   no 3D renderer. The host communicates through the emulated PL011 UART.
4. `check_display.py` requests a QMP screendump after each publication
   and compares every RGB byte with the existing host checks. Missing,
   malformed, future and expired input must leave a blank surface. A fresh
   pose, a changed pose, expiry at 100 ms, recovery and final blanking
   exercise both buffers. Duplicate and unchanged records must not flip.
   The comparison uses the same renderer in both builds. Its independent
   input sequence detects presentation errors rather than shared drawing bugs.

The synthetic clock pauses at each checkpoint until the host reads the display.
This is a deterministic correctness test. Its duration cannot estimate power-on
latency or measure a physical sensor's sample rate. The program blanks the
display and stops. It does not start Linux or transfer ownership to another
display driver.

## Reproduction

The [workflow](../../../.github/workflows/prelinux.yml) supplies the pinned
renderer checkout, cross compiler and emulator. In the configured checkout,
`make -f kernel/experiments/prelinux/Makefile host` checks just the native
replay. The `all` target also builds the ARM ELF, inspects unresolved symbols
and dynamic segments, then checks the virtual display. Outputs stay in
`_/out/prelinux`. Only the screenshots prefixed `virt-` come from QEMU.

## A1 boundary

Replace the firmware-facing interfaces one at a time. First establish the
real panel mode, pitch, backlight and framebuffer ownership after firmware
setup. Identify whether the sensor can be reached directly or requires a hub,
its power and calibration sequence, orientation and sample clock. A genuine
adapter must timestamp acquisition and advance time during rendering, so
a slow frame can expire. Preserve charging and thermal protection. A later
handoff must stop the early writer before a second owner can reuse its
memory. Verify changing measurements through that transition on the device.
See [board status](../../../hardware/miro-a1/STATUS.md) and
[display startup](../../../hardware/miro-a1/display-startup.md).
