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

[FastChat](chat.c) opens directly into a sample conversation with the
keyboard ready. Tap the top-left menu to switch between three built-in
examples or tap **+** to start a chat. The left drawer shows the active
chat and previews drafts. Each conversation keeps its own cursor, draft
and reading position. Tap the conversation to hide the keyboard and read
20 lines instead of ten. Page with the arrows beside the title. Tap the
composer to resume typing. Swipe up still opens Home.

The keyboard supports Shift, symbols, line breaks and backspace. Tap
inside the draft to place the cursor. Tapping the top or bottom line
reveals more of a long draft. **Send** appends a nonblank message to this
chat in RAM and clears its composer. Only the examples have replies.
There is no model, delivery queue, network, account initialization, disk
history or connection to the [Android app](https://github.com/isomorphisms/fastchat).

The process holds at most eight chats including the examples. Each has
a 2,048-character ASCII draft and room for 16 local messages totaling up
to 4,096 characters. The fixed arrays start in zero-filled memory. Full
histories disable Send and retain the draft. No earlier message is evicted.
Switching apps preserves this state. A process exit or reboot discards it.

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
check after the copy and before KMS submission. A stalled visible reading
expires to a blank field. The [original four-byte model](instrument.c),
reconstructed sevenths, bars and type layout are retained. A repeated
visible value renews freshness without another display update.

## One display owner

[PID 1](init.c) opens devtmpfs, reads the selector from procfs and starts
one independent renderer with fork and exec. It alone links [the DRM/KMS
backend](screen.c). It keeps two 720 × 1280 XRGB8888 buffers open across
switches. Together these take 7,372,800 bytes at tight pitch. Each launched
renderer has its own shared memory file with one 3,686,400-byte pixel area
and a readiness word. Rendering now costs one extra copy per submitted
frame. Measure this tradeoff on the actual device.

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
scanning the actual event names. A direct screen is preferred over a
compatible absolute tablet during the scan. An absent directory or missing
inotify support uses a 10 ms retry between scans. A disconnect or lost
event stream discards partial gestures and reopens input. The supported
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
  selection, stale focus, failed KMS commits, freshness, touch hotplug,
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
  FastChat typing, chat selection, draft retention, local Send and reading
  without a sensor or disk, direct
  Material Files navigation with no sensor, directory reading without
  display, a missing disk and launching from the touch picker. Host and guest captures must agree byte for
  byte. Normal application switches must not reopen the display.

## FastChat measurements

The ten FastChat rows of `boot-attempts.tsv` each represent a fresh virtual
boot with network, sensor and disk absent. They verify the first screen
and the changed screen after a tap on **h**. The first run also exercises
the longer navigation sequence. These rows stay separate from the ten
Accelerometer timings in `virtual-boot.tsv`.

The guest reports PID 1 entry to the first acknowledged display submission,
time inside each of the first two calls to `chat_draw`, and receipt of
the first effective tap in FastChat through acknowledgement of its changed
frame. The last interval includes editing, drawing, IPC, the owner's copy
and KMS submission. It excludes physical touch detection and panel scanout.
Serial logging and the one read of `/proc/self/statm` occur after the
corresponding acknowledgement. The resident count is approximate, in
4 KiB guest pages, including the shared frame. It excludes PID 1's KMS
buffers. For the ARM file size, use the ramdisk build's byte counts and
inspect `root/fastchat` with `size` for its static sections.

On Linux, `make -C instruments/accelerometer chat-bench` needs a host C
compiler, `size` and `/proc/self/smaps_rollup`. Set `CHAT_SRC` to the
corresponding directory in a baseline checkout to measure the old renderer
with the same harness. Each of 31 fresh children first touches a full
720 × 1280 buffer, types **h**, then repaints 31 times. The report gives
median and p95 host timings and process RSS including the harness, libc
and pixels. These timings exclude startup, IPC, the display copy and KMS.

## Reading the boot results

`boot-attempts.tsv` records each attempt, including failures and incomplete
runs. `virtual-boot.tsv` contains ten ordinary instrument trials only after
all controls pass. The storage field describes attached hardware. An actual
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
