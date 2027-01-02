# Native first programs

Use the same non-flashable ARM Linux experiment for three boot paths.
Select at boot with a kernel argument before `--`. The parser accepts only
the executable names compiled from [the catalog](catalog.py). It never runs
an arbitrary path. With no selector the existing Accelerometer boot is
preserved. Invalid or repeated selectors open Home.

| Argument | First interaction |
| --- | --- |
| `cheap.first=accelerometer` | Tilt and observe a new calibrated reading. Touch and storage need not be ready. |
| `cheap.first=fastchat` | Type on the on-screen keyboard. The sensor and disk can both be absent. |
| `cheap.first=material-files cheap.files=vda` | Open a directory on the attached public volume, then read a text file. |

Use `cheap.first=home` to choose the first program by touch.
Swipe up for Home, swipe left or right through the three cards, and tap
to open. Home and other programs start only on selection. Their state
survives switching while their processes live.

## Program boundaries

[FastChat](chat.c) is a native boot-time draft editor. It has a touch
keyboard, punctuation, Shift, line breaks, cursor positioning and backspace.
Up to 2,048 ASCII characters stay in RAM. A process exit or reboot discards
the draft. There is no history, account, network, send operation or automatic
transfer to the [Android application](https://github.com/isomorphisms/fastchat).

[Material Files](browser.c) implements a native read-only subset of the file
browser. The [Android app](https://github.com/zhanghai/MaterialFiles) needs a
framework. This version uses a real, separate Linux filesystem. Only
`cheap.files=vda` enables the test volume. Attach a trusted, dedicated ext2
image as the first virtio disk. Never attach private data. The guest mounts
it at `/Files` read-only with nodev, nosuid and noexec. No system partitions
or encrypted user storage are searched. Without a disk the view remains
unavailable and Home still works. A configured missing volume is retried
while visible. Folder browsing uses a sorted window of 32 entries, nine
visible rows, 12 levels and printable ASCII names up to 255 bytes. Tap a
row to open, use Prev and Next to change pages, and tap Back or swipe down
to return. Text preview is limited to 2 KiB. Hidden files, links and special
entries are omitted.

[Accelerometer](accelerometer.c) opens the sensor only when active.
[live.c](live.c) checks timestamp, units and format, rejects duplicates and
checks sample age again after drawing. The owner repeats the 100 ms freshness
check before copying and again just before KMS submission. A stalled visible reading
expires to a blank field. The [original four-byte model](instrument.c),
reconstructed sevenths, bars and type layout are retained. A repeated
visible value renews freshness without another display update.

## One display owner

[PID 1](init.c) opens devtmpfs, reads the selector from procfs and starts
one independent renderer with fork and exec. It alone links [the DRM/KMS
backend](screen.c). It keeps two 720 × 1280 XRGB8888 buffers open across
switches. Together these take 7,372,800 bytes at tight pitch. Each launched
renderer has its own shared memory file with one 3,686,400-byte pixel area
and a four-byte readiness word. The parent and child map the same backing.
The file occupies 901 pages when populated on the 4 KiB virtual guest.

After receiving the hide command, the renderer has finished drawing and
received any outstanding acknowledgement. It waits on the command pipe for
one second. A quick refocus cancels the discard. If the wait times out it
punches a hole in the first 900 pages of its own memory file, then sleeps
indefinitely. The readiness word lives on the last page.
The virtual mapping, application state and process survive. The next focus
requires a full repaint and can incur page faults. Unsupported hole punching
leaves the old allocation in place. The owner never discards another process's
pixels while a writer might still be using them. Exit releases the mapping.

Each UI frame and the first two accepted poses of a new instrument view
copy 3,686,400 bytes. The renderer reuses its static title after one sample.
PID 1 needs two successful alternating commits before both destinations have
that title. It then [copies](transfer.h) all three 114-row reading areas
starting at rows 512, 768 and 1024 (984,960 bytes), including any pixels that
must be erased from two frames ago. Recheck these bounds on a layout change.
Focus, clear and display failure invalidate reuse. On expiry the instrument
requests a direct fill in the owner's back buffer. A clear carries no pixels.
The communication protocol and frame layout require rebuilding all five
binaries together.

When the display opens, PID 1 publishes readiness in shared memory and
wakes the foreground renderer through its command pipe. This lets a
renderer already waiting for commands recheck readiness immediately.
The wake does not grant focus or carry a sensor reading. If the command
cannot be delivered the ordinary timed retry still works.

A renderer gets commands on standard input, the shared file on descriptor
3, a request pipe on 4 and a reply pipe on 5. It cannot modify its frame
again until the owner replies. The owner checks the sender and the focus
generation, copies complete rows respecting the KMS pitch and acknowledges
only after submission. A stale request is discarded, even after switching
away and back to the same renderer. A stalled handoff clears the previous
image after a 100 ms grace period. Ordinary taps wait for the new view to
be visible. Swipe up remains available. These programs are trusted peers
with equal privileges. The descriptors are a cooperation protocol, not a
sandbox. No Android takeover is implemented.

[Touch discovery](touch.c) subscribes to changes in `/dev/input` before
scanning the actual event names. PID 1 accepts a compatible absolute
tablet while waiting for a direct screen. It polls both the tablet and
directory watch. If a screen arrives, it discards any unfinished tablet
gesture and switches to the screen. An unrelated arrival leaves the current
gesture intact. With no pointer it retries every 10 ms. With a tablet it
also rescans after one second, or 250 ms without a watch. A disconnect
or lost event stream discards partial gestures and reopens input. The supported
pointer is an absolute device or slot zero on a type B screen in portrait
orientation. Only complete gestures are delivered.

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

- `host` compares 256 padded frames with the upstream renderer. It checks
  direct drawing and full and bounded transfers to alternating padded
  destinations, selection, stale focus, failed KMS commits, freshness, touch hotplug,
  editor operations, folder traversal, preview bounds and Home pages.
- `ramdisk` links five static ARMv7 ELF programs, checks unresolved symbols
  and dynamic segments, and records byte sizes and SHA-256. The ramdisk
  contains an empty mount point, with no demo files beneath it.
- [boot_test.py](boot_test.py) uses mke2fs and debugfs from e2fsprogs to
  prepare a separate expendable public disk in the test output directory.
  It boots a Cortex-A15 virtual machine with 256 MiB, Linux 5.15.149,
  virtio-gpu, an absolute tablet and, where indicated, a read-only virtio
  drive. Only the test kernel includes [sensor replay](virt_sensor.c).
  Ten fresh instrument boots verify the first virtual pixels. The first
  also covers movement, expiry, recovery, Home and both other programs.
  Additional cases cover absent and delayed sensors, absent display,
  FastChat typing and draft retention without sensor or disk, direct
  Material Files navigation with no sensor, directory reading without
  display, a missing disk and launching from the touch picker. Host and
  guest captures must agree byte for byte. Normal application switches
  must not reopen the display.

### Comparing the three programs

After these 18 cases the test starts 36 matched VMs and 12 interleaved
polling controls. Each triplet in the matched series boots
all three programs. All six orders run twice. The guest kernel, ramdisk,
display, tablet, replay sensor and read-only disk stay the same. Only
`cheap.first` changes. In each VM the test waits for input discovery and
the first usable frame, compares every pixel, swipes up once, then checks
the matching Home card and its acknowledgment. The test fails if another
program started early or the display was acquired twice.

Use the 36 `matched-` rows in `boot-attempts.tsv` from a complete passing
run. Each program has 12 samples. The missing-device controls have separate
rows with blank timing columns.

- `guest_pid1_to_commit_ns` ends when the renderer records acknowledgment of
  the first reading, empty draft or loaded directory. A storage waiting
  screen does not qualify. `guest_pid1_to_frame_and_input_ns` ends at the
  later of that event and input discovery.
- `guest_swipe_to_home_commit_ns` runs from PID 1 recognizing the completed
  swipe to Home recording its first acknowledgment. It includes the trace
  write and launching Home. It excludes motion, input delivery and display
  scanout. Typing and opening a folder remain separate functional checks.
- `host_launch_to_verified_ready_pixels_ns` includes launching QEMU, waiting
  for both markers and verifying the first screenshot. Keep host and guest
  intervals separate.

### Measuring the display wakeup

Pair each `matched-NN-accelerometer` row with `poll-NN-accelerometer`
in the same run. Both VMs use the same image and replay. The control adds
`test.poll_display` to suppress the wake command. The order within each
pair alternates. Keep all pairs, including those where the renderer saw
the ready word before it saw a command. `wake_seen` means a command was
read before the first successful readiness check. It cannot establish
whether the child had already gone to sleep.

Four guest intervals sum to the time from display open to the first
Accelerometer acknowledgment.

| Interval | Includes |
| --- | --- |
| Open to buffers | Publishing readiness, scheduling and the renderer observing the ready word |
| Buffers to sample | Waiting for the replay device to return a fresh reading |
| Sample to drawn | Reading the record, validation, model conversion and drawing |
| Drawn to acknowledgment | Submission, copying, freshness checks, KMS and the reply |

The draw timestamp uses the existing freshness check. The renderer logs
the breakdown after recording the first acknowledgment. The replay
timestamps a sample on read. A physical sensor can acquire it earlier.

## Display cost experiment

After the ordinary boots, [the test](boot_test.py) runs five separate
`test.display` boots with the same ramdisk. Four cross full or bounded
copies with retaining or immediately releasing hidden pages. The controls
`test.full`, `test.keep` and `test.drop` apply only alongside `test.display`.
The fifth uses the normal one-second delay. The virtual kernel cycles
three poses three times at half-second intervals. The host compares every image with the existing
reference pixels, then exercises the same 16 navigation actions. The probe
requires one display acquisition, 25 commits, no stalled handoff clear and
an idle snapshot of 904 resident renderer pages after visiting all four
programs (3,604 with retention). Read `full-keep.log`, `bands-drop.log`,
`bands-keep.log`, `full-drop.log` and `bands-idle.log` in the workflow
artifact. The last probe then checks four more frames, including the
original FastChat draft after its hidden pixels were released. An earlier
control with the original renderer and frame layout is
[the instrumentation commit](https://github.com/fuego-ironworks/cheap-phone-os/commit/6384e2a6ee91cc286202bc1e81b719ca6cb6a58f).

The trace records pitch and allocation bytes per KMS slot, resident pages
per new file and summed across live files using mincore, bytes per transfer
and guest time around the copy loop. The later snapshot runs on a subsequent
event-loop turn at least 50 ms after a commit (1.25 s for the delayed
policy). The six switch intervals in the common sequence
begin at focus entry and end after the blocking KMS call. Serial diagnostics
perturb this separate run. Host timings use ordinary memory and omit IPC
and KMS. Neither experiment establishes physical bandwidth or visibility.

## Reading the boot results

`boot-attempts.tsv` records each attempt, including failures and incomplete
runs. `virtual-boot.tsv` contains ten ordinary instrument trials only after
all 66 boots pass. The storage field describes attached hardware. An actual
directory read requires `files_ready_ns`. PID 1 no longer launches Files
during ordinary Accelerometer timing. The timing table replaces the old
Files-ready column with `guest_pid1_to_display_open_ns`. The last milestone
in `guest_pid1_to_all_ns` is now the later of the first valid instrument
commit and input discovery. Do not compare this with the former three-event
metric. A commit alone does not prove that visible pixels changed.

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
