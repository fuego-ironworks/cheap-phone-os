# What the PinePhone port teaches us about first use

Norman Feske [ran each driver in a small Linux system](https://genodians.org/nfeske/2021-05-12-pine-fun-linux)
before moving it into a Genode component. Linux supplied a working reference.
If the same input produced different events after the move, he could compare
the driver's calls in both environments to find missing Linux behavior.

For the [display](https://genodians.org/nfeske/2021-12-21-pine-fun-display),
he followed the device tree's `compatible` string to the driver, bisected
kernel options and pruned the device tree. The [Genode port](https://github.com/genodelabs/genode-allwinner/commit/c1d088ef5d9d4c82ffa761f672c33f70431dec31)
used a Linux compatibility layer and a test pattern with a visible border.
For [touch](https://genodians.org/nfeske/2022-03-16-pine-fun-touchscreen),
he checked events without a GUI. The [Goodix build](https://github.com/genodelabs/genode-allwinner/blob/220814ed2765d9913355695cca36188a398b2626/src/drivers/touch/goodix/target.mk#L33)
shows exactly which device-tree node he selected.

The surprise came when combining them. Both components wanted to control
shared hardware. Genode [assigned clocks, resets and power to the platform
driver](https://genodians.org/nfeske/2022-05-03-pine-fun-trimming-drivers)
and pins to a separate driver. One [interrupt pin](https://github.com/genodelabs/genode-allwinner/blob/220814ed2765d9913355695cca36188a398b2626/recipes/raw/drivers_interactive-pinephone/drivers.config#L58-L65)
even serves as an output during reset and an input afterwards.

## What shares hardware in the SP9863A donor?

These are Motorola's ARM32 1H10 reference assignments. The A1's merged
device tree and observations on the phone must settle its actual wiring.

* **Touch.** The [overlay](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sp9863a-1h10_go_32b-overlay.dts#L338-L357)
  names FT5436 on I²C3 at `0x38`. The [GPIO order](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/input/touchscreen/adaptive-ts/ats_loader.c#L14-L19)
  gives AP GPIO 145 for reset and 144 for interrupts. The loader
  [can match on vendor alone](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/input/touchscreen/adaptive-ts/ats_loader.c#L219-L247).
  A successful match cannot establish the exact controller model.
* **Display.** The [panel](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sp9863a-1h10_go_32b-overlay.dts#L240-L247)
  uses AP GPIOs 4 and 5 for bias and 50 for reset. Its [backlight](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sp9863a-1h10_go_32b-overlay.dts#L26-L29)
  uses PWM1. [PWM](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sharkl3.dtsi#L690-L705) and
  [I²C3](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a.dtsi#L954-L958) reference the same `ext_26m`
  source through distinct gates. A shared clock source alone proves no
  contention. The [display processor, DSI and graphics processor](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a.dtsi#L1103-L1136)
  all reference the same `CLK_DISP_EB` gate. Preserve it when trimming graphics.
* **Accelerometer.** The [hub node](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sp9863a-mach.dtsi#L338-L340)
  omits the endpoint override, so [probe defaults to PM_SYS](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L2897-L2902).
  [SIPC and the system timer](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/Kconfig#L7-L13) are prerequisites.
  The [modem include](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sc9863a-modem.dtsi#L82-L107) also describes
  the PM_SYS channel. Dropping that file to defer LTE would lose the channel.
  A pre-Linux implementation using this path must account for
  [calibration and firmware files](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L676-L730) before mounts exist.

## Three tests for Cheap Phone OS

| Experiment | What would establish that the cut worked? |
| --- | --- |
| Minimal SharkL3 Linux | Compare resolved configurations and image sizes. For each removed group, retest display edges, raw input and a changing sensor reading on matching hardware. A linked kernel only establishes buildability. |
| Modular Linux | With input absent, show the selected first program. Load the input driver and verify the first gesture changes the expected pixels without reopening the display. Record both times. FastChat needs a keypress and Material Files needs a successful open. |
| Before Linux | Feed the same poses and stale samples to the standalone and Linux renderers. Compare pixels. On hardware, verify a new sample after tilt and continuous display updates during ownership transfer to Linux. |

The [A1 evidence](../../hardware/miro-a1/STATUS.md#current-map) identifies
FocalTech FT5x46 on I²C3 at `0x38` and Android's Silan `acc_sc7a20`.
The touch supply and sensor routing remain unknown. Before deferring touch,
check the merged A1 device tree for rails and resets shared with the panel.
Before assuming direct sensor access, distinguish a host bus from the
[donor hub's firmware path](accelerometer/README.md). QEMU cannot establish
either connection. The PinePhone sources above describe the method. These
experiments import no Genode driver code.
