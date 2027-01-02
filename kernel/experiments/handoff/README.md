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
| 0x48000000 | Concurrent test only. 16 bytes for the virtual firmware interface, CPU and test control |
| 0x49000000 | Concurrent test ELF, private surfaces and stacks outside Linux RAM |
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
   beyond the 128 MiB that the guest kernel may allocate. Linux sees both
   processors. `maxcpus=1` defers bringing the second online. The build
   requires CPU hotplug and rules out the framebuffer console, boot logo and
   Linux fw_cfg driver. Only the worker configures RAMFB.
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
4. [PID 1](screen_fb.c) checks the exact simplefb mapping and touches its
   private staging pages before notifying the renderer. This takes first-write
   page faults out of the sample's age budget while CPU 1 still owns the
   display. The cost remains in Linux startup. PID 1 requests ownership
   only when it has staged a complete replacement. Accelerometer must
   still have more than one 50 ms handshake timeout left in its age
   budget. Otherwise PID 1 returns the normal superseded status and the
   renderer takes a fresh sample. The old writer keeps running. The
   harness records the retry count and checks for a newer sample.
   The worker finishes its current write, issues a memory barrier and acknowledges
   that it has stopped. If PID 1 rejects a late acknowledgment, it
   permanently refuses this mapping and signals the worker to clear the
   old reading. If a CPU stops executing entirely,
   these software checks alone cannot guarantee expiry.
5. Linux starts its own sample clock. The test rejects an Accelerometer
   frame that is already 100 ms old at the end of the first copy or
   the subsequent switch acknowledgment. A rejected test cannot undo
   pixels already shown. Production code would need to enforce freshness
   through presentation on real hardware.
6. After the first successful takeover PID 1 opens the test-only
   `/dev/return-core` once to schedule [kernel work](boot_marker.c). The
   app does not wait for hotplug. A stopped writer can still be executing.
   Linux requires a matching transfer state and PSCI `AFFINITY_INFO` OFF
   before `add_cpu(1)`. A synchronous Linux call on that processor must
   then read back the same hardware affinity with both CPUs online.

The [test matrix](overlap.py) repeats the three first-program choices.
It also holds back the Linux replay sensor for 1.5 seconds, first with
the early instrument continuing, then with the early source dropping out
after its flat reading. Only the dropout should produce a blank. Neither
Linux nor the early program should turn a stale reading into a new sample.

A negative control for each firmware method parks the worker in `WFI` after
the final flip. Linux must still show the correct image. If the core stays
powered, the kernel rechecks once per jiffy for up to a second and abandons
reclamation. A missing reply, a failed hotplug or a false claim of reuse
cannot satisfy this control. No wait is added when the core is already off.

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

The Linux sample age ends at the activation marker. The two core intervals
start there and at the first kernel observation of OFF, respectively. The
first includes notification and scheduling. The second ends on return
from the call to the restarted CPU and includes Linux hotplug. The guest
boot clock cannot measure electrical switching time.

The harness runs five scenarios × two display methods × two firmware
methods, alternating display order. It adds two parked-core trials and
three serial controls. It rejects a partial image in flip mode. A fixed scanout can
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

### How the firmware starts the second CPU

The host [reads](firmware.py) the unedited QEMU device tree. It checks
both CPU nodes and the PSCI binding, then supplies the method and target
in a compact record alongside the kernel and ramdisk. The freestanding image needs
only that record. QEMU's [virtualization
setting](https://github.com/qemu/qemu/blob/v8.2.0/hw/arm/virt.c#L2094-L2110)
selects HVC or SMC. Both execute the same ELF per display method.
[Early code](overlap.c) checks the boot CPU, reported PSCI revision,
and that the worker is off. The secondary checks its own affinity,
execution mode and PSCI context. CPU 0 requires both the first image and
an ON report before entering Linux. The one-second readiness timeout
starts after CPU_ON. The host still bounds the entire test if a simulated
processor or timer stalls.

The [Linux 5.15.149 ARM32 reference](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sc9863a.dtsi#L52-L70)
uses Cortex-A55 cores, affinity `0x100` for CPU 1 and
[SMC](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sc9863a.dtsi#L196-L199),
as does the earlier [4.14 donor](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a.dtsi#L64-L68).
The [two-CPU fixture](test_firmware.py) exercises decoding `0x100`.
The actual virtual machines have two Cortex-A15 CPUs, affinity 1 for the
worker, and [emulated firmware](https://github.com/qemu/qemu/blob/v8.2.0/target/arm/tcg/psci.c#L76-L156).
The parser deliberately accepts only two-CPU test machines.

The [32-bit U-Boot example](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/loader_common.c#L443-L449)
does not exercise the ARM64 secondary startup call there. The actual A1
still needs verified pre-Linux services, memory reservation, coherency,
power and thermal measurements, a [real sensor source](../../../hardware/miro-a1/early-sensor.md)
and [physical display handoff](../../../hardware/miro-a1/display-startup.md).
The virtual kernel retains the RAM limit after the worker exits.
Reclaiming the processor does not reclaim that memory.
Do not deploy this memory map or firmware entry on a phone.
