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

## Does the instrument keep changing while Linux boots?

The first test above remains the single-core control. A paired experiment
runs Linux on virtual CPU 0 while CPU 1 keeps drawing. This second test uses
the same application renderer, one virtual display, a
virtual ARM counter that advances during drawing, and a synthetic sensor.
All addresses and CPU startup instructions are specific to this VM.

1. The [worker](worker.S) starts through QEMU's emulated PSCI interface.
   The entire ELF, BSS and two stacks live at 0x49000000 in a 16 MiB region
   beyond the 128 MiB that the guest kernel may allocate. The Linux device
   tree excludes CPU 1 and its topology references. The build checks that
   Linux SMP, framebuffer console, boot logo and the Linux fw_cfg driver
   are off. Only the worker configures RAMFB.
2. [CPU 1](overlap.c) publishes the A1 pose through RAMFB. CPU 0 waits for
   a single host pixel check before entering Linux. After that point the
   host samples the image without pausing either CPU at checkpoints.
   CPU 1 continuously polls a virtual timer. The fixture generates fresh
   records at roughly 5 ms intervals when the CPU is available.
3. Only a [kernel initcall](boot_marker.c) can authorize the first pose
   change. It writes to a 4 KiB page just after the 3,686,400 visible bytes.
   A second initcall snapshots completed updates before userspace. Linux
   does no waiting at either checkpoint. The test requires a positive count
   and a host capture of the flat pose. Further poses alternate on a 120 ms
   schedule. The display can update even when PID 1 has no reading yet.
4. [PID 1](screen_fb.c) checks the exact simplefb mapping. It requests
   ownership only when it has staged a complete replacement. The worker
   finishes its current write, issues a memory barrier and acknowledges
   that it has stopped. If PID 1 rejects a late acknowledgment, it
   permanently refuses this mapping and signals the worker to clear the
   old reading. If a CPU stops executing entirely,
   these software checks alone cannot guarantee expiry.
5. Linux starts its own sample clock. The test rejects an Accelerometer
   frame that is already 100 ms old at the end of the first copy or
   the subsequent switch acknowledgment. A rejected test cannot undo
   pixels already shown. Production code would need to enforce freshness
   through presentation on real hardware.

The [test matrix](overlap.py) repeats the three first-program choices.
It also holds back the Linux replay sensor for 1.5 seconds, first with
the early instrument continuing, then with the early source dropping out
after its flat reading. Only the dropout should produce a blank. Neither
Linux nor the early program should turn a stale reading into a new sample.

### Same application, two ways to present

* **Copy.** The worker renders into private memory and copies each
  changed pose to the active address, 0x4e000000. After the worker
  stops, Linux accepts ownership and copies its first complete image to
  the same address. The display can read that memory during either copy.
* **Flip.** The worker alternates two separate 720 × 1280 surfaces,
  changing the [RAMFB address](https://github.com/qemu/qemu/blob/v8.2.0/hw/display/ramfb.c#L70-L104)
  via fw_cfg after each paint. The fixed Linux framebuffer stays hidden.
  After the worker stops drawing, PID 1 finishes copying to that hidden
  surface, then tells the worker to switch addresses once more. PID 1
  requires a second acknowledgment. The worker exits. No timeout can
  substitute for an acknowledgment.

The early renderer needs one extra 3,686,400-byte buffer in flip mode.
The two early buffers use 7,372,800 bytes. The inherited Linux surface,
control page and Linux staging area are identical in both tests. Neither
case changes the 128 MiB guest RAM limit. Later Linux updates through
simplefb can still tear. The address switch is a QEMU experiment, with
no assumption that a physical controller accepts a change mid-scan.

### Reading the results

The workflow saves the display checks, logs and `overlap.tsv`. Run
`make -f kernel/experiments/handoff/Makefile -f kernel/experiments/handoff/overlap.mk overlap`
after the workflow's `kernel-image` step. The three clocks are separate.

* The host interval starts just before QEMU launch and ends after the
  first full image comparison. It excludes device-tree preparation,
  actual firmware, sensor startup, panel initialization and light output.
  The kernel and ramdisk are already supplied by the emulator.
* The ARM physical counter measures the time from CPU 1 observing the
  Linux signal to completing its first changed image. It includes the
  copy or address switch. Only the low 32 bits are recorded. Reject a wrapped interval.
* Guest boot time measures PID 1 entry and Linux frame acknowledgment.
  Request to ack includes CPU scheduling and any outstanding worker copy.
  Ack to written covers PID 1 finishing its first copy. Written to active
  measures the extra address switch acknowledgment in flip mode. Zero in
  copy mode means there is no such step. The guest timestamps do not
  measure physical scanout.

The harness samples the same five scenarios once per method and alternates
method order. It rejects a partial image in flip mode. A fixed scanout can
show parts of two frames. [Pixel checks](transitions.py)
compare all RGB triples of an incomplete capture against pairs of expected
neighboring images. A color absent at that position in both candidates rules out the pair.
A capture with no matching pair fails the run. Count a
mixture separately from complete images. `most_runs` counts switches between
old and new pixels plus one, skipping identical pixels in both images.
Screen sampling can miss short events. Neither zero observed blanks nor
zero observed mixtures proves uninterrupted or tear-free output.

The extra core polls throughout startup and the host repeatedly captures
screens. Compare Linux time only under comparable load. This demonstrates
overlap and exclusive ownership, without estimating an A1 speedup.

### Why CPU 1 is still a board question

QEMU uses [PSCI through HVC](https://github.com/qemu/qemu/blob/v8.2.0/hw/arm/virt.c#L2094-L2110)
and target 1 here. The related ARM32 SC9863A device tree describes
[CPU 1 as 0x100](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a.dtsi#L64-L68)
and specifies [PSCI via SMC](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a.dtsi#L463-L466).
That is a [Linux secondary CPU interface](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/kernel/psci_smp.c#L52-L57).
The [32-bit U-Boot path](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/loader_common.c#L443-L449)
does not exercise the ARM64 secondary startup call there. We still need
the actual A1 firmware to establish which services are available before
Linux, how to reserve memory and one CPU, and how to return that CPU.
The real panel, clocks, sensors, coherency and power budget remain open.
Do not deploy the virtual memory map or firmware entry on a phone.
