# First-program boot experiments

These are independent comparisons. The A1 goal starts at the power button
on a fully off device. None of the measurements below includes that edge.
The [PinePhone study](pinephone.md) maps the Genode method to concrete
clock, reset and sensor dependencies in the 1H10 reference sources.

## 1. Which kernel code can we leave out?

The [two ARM builds](https://github.com/fuego-ironworks/cheap-phone-os/actions/runs/53211260839)
used the same [4.14.199 donor](../BRINGUP.md), patch set and compiler.
The [trim fragment](minimal/trim.config) removes accessory support including
USB network adapters, USB sound cards, PPP, drawing tablets and game
controllers. Kconfig resolved 37 differences.

| ARM donor | zImage bytes | Built-in options | Module options | text + data + bss bytes |
| --- | ---: | ---: | ---: | ---: |
| Stage 0 | 7,550,672 | 1,359 | 6 | 19,873,806 |
| Trimmed | 7,307,712 | 1,322 | 6 | 19,313,614 |

That saves **242,960 bytes (3.22%)** in the compressed image. The section
sums are linker output, not runtime memory. Both builds require Binder IPC,
BinderFS, the `binder,hwbinder,vndbinder` device list and ashmem. The
[existing service contracts](../../AOSP-INTAKE.md#4-kernel-facing-userspace-runtime-and-process-machinery)
remain relevant even though our native renderers use pipes and shared memory.
The [checker](minimal/compare.py) also guards the donor's display, touch,
sensor, storage, thermal, charging and watchdog options. This establishes
buildability. Boot speed on the stock A1 kernel remains unknown.

## 2. Does rendering during input startup help?

The [matched run](https://github.com/fuego-ironworks/cheap-phone-os/actions/runs/53211982716/job/164782721360)
used one Linux 5.15.149 virtual ARM kernel, an actual loadable input driver
and the [same ramdisk](modular/README.md) for each pair. Four boots per cell,
with alternating order. The missing-module control displayed FastChat and
reported no input. All 48 positive boots showed the intended first frame and
accepted an upward swipe to the correct Home card.

Guest medians in milliseconds from PID 1. The arrows show waiting for the
module first → loading it concurrently. Both means the later of frame
acknowledgment and input-device open, computed separately for every boot.

| First program | Added wait | First frame | Both ready |
| --- | ---: | ---: | ---: |
| Accelerometer | 0 | 91.4 → 94.6 | 91.4 → 94.6 |
| FastChat | 0 | 72.7 → 77.8 | 72.7 → 77.8 |
| Material Files | 0 | 79.3 → 83.5 | 79.3 → 83.5 |
| Accelerometer | 210 | 301.2 → 82.7 | 301.2 → 241.0 |
| FastChat | 210 | 284.0 → 61.0 | 284.0 → 251.8 |
| Material Files | 210 | 289.1 → 67.1 | 289.1 → 242.3 |

The 210 ms condition injects **two synthetic waits** based on a donor
controller. Every overlapping boot in that condition displayed a frame before
input discovery. With no added wait, the overlapping first-frame medians
were 3–5 ms slower. Measure the actual reset and dependencies before changing
any default. Readiness alone does not time the first accepted key or file open.

The [48 records](receipts/input-2027-01-01.tsv) transcribe the complete
guest timing fields used here from the linked job log. Use
`python3 -B kernel/experiments/receipts/summary.py` to reproduce the table.
The [rejected run](https://github.com/fuego-ironworks/cheap-phone-os/actions/runs/53211599529/job/164781474587)
requested 210 ms but the loader reported zero. The trailing newline of
`/proc/cmdline` had hidden the last option. A [parser regression](modular/test_token.c)
and guest delay checks cover this failure.

## 3. Can a native program run before Linux?

The [bare ARM run](https://github.com/fuego-ironworks/cheap-phone-os/actions/runs/53211494047/job/164781144171)
started [Accelerometer](prelinux/README.md) without Linux, libc, a ramdisk or
a display server. All six 720 × 1280 screen captures matched the expected
pixels. Its code and read-only data occupied 96,373 bytes. Its two pixel
buffers alone occupy 7,372,800 bytes. Both the sensor sequence and its clock
are replay fixtures. A physical reading needs a calibrated sensor adapter
and a real acquisition timestamp.

The [handoff run](https://github.com/fuego-ironworks/cheap-phone-os/actions/runs/53212475011/job/164784322813)
then tested [a single virtual framebuffer](handoff/README.md) across Linux
entry. In three fresh VMs the ARM program displayed all six states, cleared
the expired reading and branched into Linux. Each time Linux registered
simplefb at the same address and the selected first program matched the
expected pixels. The three choices were Accelerometer, FastChat and
Material Files. There is a deliberate blank interval while Linux starts.
A single-buffer copy can tear. No uninterrupted physical output is claimed.

The [concurrent experiment](handoff/README.md#does-the-instrument-keep-changing-while-linux-boots)
keeps the early renderer on a separate virtual ARM core. Linux signals a
pose change and counts completed frames before starting userspace. PID 1
waits until it has a replacement frame before requesting ownership.
The late-sensor and dropout tests distinguish a changing reading from
a frozen picture. The single scanout can still tear.

The [host checks](../../.github/workflows/boot-receipts.yml) exercise
malformed framebuffer descriptions, publication, donor config changes
and timing reconstruction separately from the virtual ARM runs.

## Physical test still required

Recover the A1 device tree, verify rail and clock ownership, identify the
actual sensor path and measure from the power edge through a visible change.
[Board status](../../hardware/miro-a1/STATUS.md) lists the unknowns. No A1
image is packaged or flashed by these experiments.
