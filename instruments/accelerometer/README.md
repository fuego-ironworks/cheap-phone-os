# Accelerometer, first reference application

**MIRO A1 acceptance** — Start with power off. From the physical power
button edge, the lit panel must show a fresh, correctly scaled acceleration
vector in under 1,000 ms. Tilt the phone and check the change. Test rotation
on all axes. Record failures as well as successful runs. Suspend, restarting
an application and rebooting from Android are separate experiments.

This is a standalone instrument. Linux executes the instrument itself as
PID 1. The ramdisk has a device directory and one static ARMv7 EABI program.
It requires VFPv3-D16. There is no service registry, package discovery,
Android runtime, dynamic loader, launcher, input method, network or storage
scan on this path. The original diagnostic stage 0 stays available separately.
This mode does not start Android or implement a later display handoff.

## What actually runs

1. [init.c](init.c) records entry on the kernel boot clock and mounts
   devtmpfs. It opens the sample stream before setting up the display,
   so an asynchronous sensor can settle while the display is prepared.
2. [screen.c](screen.c) uses Linux DRM/KMS directly. It selects a connected
   720 × 1280 output, a compatible controller and two mapped XRGB8888 buffers.
   It checks the actual pitch and size. Two tightly packed buffers cost
   7,372,800 bytes. A mode mismatch keeps the instrument waiting.
3. [live.c](live.c) accepts a new timestamped sample, checks it again after
   rendering and submits the first valid frame with a blocking modeset.
   No zero placeholder is submitted. Zero acceleration *with* a valid event
   remains a valid reading. Duplicate timestamps cannot keep old data alive.
   A 100 ms freshness limit is a design choice for the experiment. At expiry
   it submits a blank field, then resumes when input recovers.
4. [instrument.c](instrument.c) uses the original four-byte compact model,
   reconstructed sevenths, bars and glyphs. The retained code advances
   after a successful display submission. Fresh events with the same code
   avoid repainting. After both buffers have been painted once, only the
   three changing bands are cleared and redrawn.

The build takes five files from the [pinned Accelerometer sources](https://github.com/Ashtray-Archer/utilities-android-phone-user/tree/3d3422f69166074a89d23e3bfb229cd31e91010e/accelerometer).
[prepare.py](prepare.py) verifies their digests, translates ICK division for
the stage-0 C compiler, extracts the platform-independent code and prepares
the glyph masks before boot. A pin change requires reviewing the extraction
and pixel comparison. The host comparator runs the upstream drawing code
with a memory window and the original dynamic glyph cache.

## Hardware boundary

The A1's [Android sensor receipt](https://github.com/Ashtray-Archer/utilities-android-phone-user/issues/43#issuecomment-5712003611)
identifies a Silan `acc_sc7a20`. It establishes one Android sample and an
advertised minimum period of 5 ms. The pre-Android driver remains unknown.
The new `/dev/accelerometer` contract describes **what a board adapter must
produce**. It is not an observed vendor node.

Each nonblocking read returns the latest complete 24-byte little-endian
[record](live.h) or EAGAIN. Bytes 0–7 are unsigned CLOCK_BOOTTIME
nanoseconds at acquisition. Bytes 8–19 are signed 32-bit X, Y and Z in
millionths of m/s², gravity included, in the same orientation as Android.
Bytes 20–23 are the literal bytes ACC1. Report faults instead of recycling
an old value under a new timestamp. The input loop requests a new reading
after 5 ms. Measure actual acquisition, scheduling and display latency
separately.

[The donor sensor hub experiment](../../kernel/experiments/accelerometer/README.md)
isolates fixed waits during firmware initialization. It neither provides
a calibrated A1 adapter nor modifies the normal bring-up build. The real
panel, backlight, rails, firmware, axis map and device tree need verification.
The dimensions are an explicit test choice. The touchscreen configuration
alone cannot establish a display mode.

## Reproduce off-device

The [build and test workflow](../../.github/workflows/accelerometer.yml)
pins the application and kernel sources. The host Make target takes
`UPSTREAM` pointing to the pinned utilities checkout. The ramdisk target
also needs the ARM Linux cross compiler, Linux headers, cpio and gzip.
Generated output goes under `_/out/accelerometer`.

- `host` checks 256 padded frames against the original drawing code and
  tests missing, future, repeated, expired, malformed and out-of-range events,
  failed presentation and recovery. Timings cover model and rasterization
  into touched host memory only.
- `ramdisk` links without libc, checks unresolved symbols, and records
  byte counts and SHA-256 for the executable and compressed archive.
- The virtual test boots a generic Cortex-A15 with 256 MiB, Linux 5.15.149
  and virtio-gpu. Only the test kernel contains [virt_sensor.c](virt_sensor.c).
  The first pose replays the A1 receipt rounded to six decimal places.
  Two other poses and a signal dropout are synthetic. [boot_test.py](boot_test.py)
  checks the first virtual display image across ten fresh VM processes.
  The first trial also compares the remaining poses and stale-screen output.
  An eleventh boot omits the sensor. A KMS acknowledgment alone cannot pass
  the test. Each run saves its timing series in `virtual-boot.tsv`.

The guest clock begins in Linux. The host timer begins before launching QEMU
and includes emulator startup, guest execution and screen capture. Neither
clock includes a physical A1 power controller, boot ROM, firmware, sensor
or panel. Never subtract an emulator timing from the one-second physical
budget.

## What remains on the phone

Use [the A1 board evidence](../../hardware/miro-a1/STATUS.md) and
[recovery prerequisites](../../kernel/BRINGUP.md) before boot packaging.
Keeping the existing charging and thermal protections is part of bring-up.
Verify the device tree, display state and sensor producer first. Correlate
the power edge and first visible numbers with high-speed video or a hardware
trace. Record firmware handoff, kernel entry, PID 1, first genuine sample,
buffer readiness, KMS acknowledgment, light output and response to tilt.
Report the distribution and the worst misses over repeated cold starts.
If the delay is already over budget before PID 1, move the investigation
into firmware and kernel initialization.

This is a non-flashable engineering build. Physical A1 acceptance is **UNKNOWN**.
