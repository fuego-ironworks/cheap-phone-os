# Accelerometer, first reference application

**MIRO A1 acceptance** — Start with power off. From the physical power
button edge, the lit panel must show a fresh, correctly scaled acceleration
vector in under 1,000 ms. Tilt the phone and check the change. Test rotation
on all axes. Record failures as well as successful runs. Suspend, restarting
an application and rebooting from Android are separate experiments.

## What actually runs

1. [init.c](init.c) records entry on the kernel boot clock, mounts devtmpfs
   and starts two independent programs with fork and exec. Accelerometer is
   the first child and the second userspace program. Linux has already
   allocated [PID 2 to a kernel thread](https://github.com/gregkh/linux/blob/458ce51d0356ee60c93f9f807d9827cf2a41643d/init/main.c#L699-L718).
   Files starts without waiting for a sample or a display. Its first directory
   read happens independently. The scheduler decides which child runs first.
2. [Accelerometer](accelerometer.c) opens the sensor stream before preparing
   the display, allowing a real asynchronous sensor to settle during setup.
   [screen.c](screen.c) uses Linux DRM/KMS directly. It selects a connected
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

## Switching programs

Swipe up in either application for [Home](home.c). Swipe left to Files,
right to Accelerometer, and tap to switch. The first swipe up starts a
third child on demand. Each [app](accelerometer.yaml) has a [manifest](files.yaml)
naming the executable, label, icon and color. [catalog.py](catalog.py)
accepts a strict four-line YAML subset for these two programs. It prepares
the labels and icons at build time. Changing this catalog requires a rebuild.
There is no scan, image decoder or YAML reader in the boot path.

[Files](browser.c) browses a sample tree in the ramdisk. Tap Notes, then
level.txt. Tap Back or swipe down to return. The footer also scrolls text
and moves the selection. The browser expects a trusted immutable tree, up
to 32 entries per listing, eight levels, printable ASCII names up to 63
bytes and a 2 KiB text preview. It does not mount phone storage, write
files or run the Android Material Files package.

PID 1 reads [evdev](touch.c), sends fixed-size commands over a pipe per
child and reaps exited processes. It accepts one absolute pointer or
multitouch slot zero, assuming portrait orientation. A swipe completes
on release at 72 pixels or more along its dominant axis. Hidden programs
block on their pipes. Switching closes the old display and reacquires it
in the new process. This can cause a visible gap on real hardware. A
future handoff should measure that gap and any panel reset. The programs
are trusted peers with the same privileges and no sandbox.

All four ARMv7 EABI programs link statically, use VFPv3-D16 as the build
target and invoke Linux directly through [sys.c](sys.c). No shared libc,
Java runtime, package manager, window system or network service starts.
The original diagnostic stage 0 stays separate.

## Renderer provenance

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
See the [firmware trace](../../hardware/miro-a1/display-startup.md).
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
  into touched host memory only. Host tests also use a temporary filesystem,
  check evdev frames and gestures, and generate reference images for Home
  and Files.
- `ramdisk` links without libc, checks for unresolved symbols and dynamic
  segments, then records sizes and SHA-256 for each executable and the archive.
- The virtual test boots a generic Cortex-A15 with 256 MiB, Linux 5.15.149
  with virtio-gpu and an absolute tablet. Only the test kernel contains [virt_sensor.c](virt_sensor.c).
  The first pose replays the A1 receipt rounded to six decimal places.
  Two other poses and a signal dropout are synthetic. [boot_test.py](boot_test.py)
  checks the first virtual display image across ten fresh VM processes.
  The first trial also compares the remaining poses and stale-screen output.
  It then injects pointer events through the emulated tablet, checks both
  Home pages, opens two files, and returns to the tilted instrument.
  An eleventh boot omits the sensor and still exercises Files. No measurement
  may appear on that boot. Screens must match the host references byte for
  byte. A twelfth boot removes the virtual GPU but keeps the sensor. The
  instrument must read and discard a fresh record while waiting for the
  display. Files must still load, and there must be no instrument commit.
  A thirteenth boot keeps the sensor openable but withholds data for 1.5 s
  from its first read. The test kernel logs `first_read_ns` so display
  setup does not count toward that delay. This crosses the one-second waiting
  diagnostic. The test requires the wait, a later fresh replay, the first
  commit and matching virtual pixels. The delay is a test input only.

## Reading the boot results

`boot-attempts.tsv` records each attempted boot before QEMU starts. An
interruption leaves `INCOMPLETE`. An exception records `FAIL` with the
diagnostic and stops the run. A missing device can pass its own control
only when the guest behaves as expected. For example, `unshown_sample_ns`
is required without a GPU. The guest emits `sample_ns` only after successful
presentation, so that event fails either missing-device control.

The test removes any previous `virtual-boot.tsv` before starting. It publishes
a new table of ten normal boots only after all thirteen boots pass. In that
table, `guest_pid1_to_all_ns` measures from PID 1 to the **last** of three milestones in
the guest. Those are the first valid instrument commit, Files completing
its initial directory read, and init opening a recognized input device.
It excludes on-demand Home startup and subsequent app switching. The
screen capture separately proves that the first image reached the virtual
display. These tests exercise a page change on release. They do not
establish a 20 ms touch-to-light latency.

The guest clock begins in Linux. The host timer begins before launching QEMU
and includes emulator startup, guest execution and screen capture. Neither
clock includes a physical A1 power controller, boot ROM, firmware, sensor
or panel. Never subtract an emulator timing from the one-second physical
budget. Both tables identify the sensor and display fixtures and list the
physical stages left out. The recorded A1 vector gets a new timestamp when
the test kernel serves it. A fresh guest timestamp cannot establish how
long a real sensor takes to become ready. Physical acceptance stays
`NOT_VERIFIED`. Elapsed time on the A1 and the error of using VM time to
predict it are both `UNKNOWN`. Repeating a virtual boot measures variation
in the VM. It cannot tell us the size or even the sign of that error.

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
