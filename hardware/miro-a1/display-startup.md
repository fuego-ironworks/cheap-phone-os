# From the A1 power button to a lit reading

**Physical time remains unknown.** The [stock A1 partition inventory](https://github.com/fuego-ironworks/cheap-phone-os/blob/bde24decfc66a2f027c8912c286cabbe7f396109/hardware/miro-a1/README.md#L15-L68)
includes SPL, SML, TrustOS, U-Boot, `uboot_log`, `pm_sys` and boot images.
It establishes neither the code running in each stage nor the elapsed time.
The [A1 panel and backlight wiring](https://github.com/fuego-ironworks/cheap-phone-os/blob/bde24decfc66a2f027c8912c286cabbe7f396109/hardware/miro-a1/STATUS.md#L34-L38) are unresolved.
Virtual boot starts after the hardware would have supplied working memory.
It omits board power sequencing, firmware, eMMC reads, physical panel
bring-up and scanout. The public sources below describe related boards.

## How a 1H10 bootloader gets pixels on glass

In the JingPad BSP example, [SharkL3 startup](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/chipram/arch/arm/cpu/armv8/sharkl3/mcu.c#L728-L754)
sets clocks, regulators and DDR pins and initializes RAM. The [32-bit board
configuration](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/include/configs/sp9863a_1h10_32b.h#L322-L339)
enables a splash and four panel drivers. [Normal boot](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/boot_mode.c#L73-L85)
asks for LCD and backlight. U-Boot [initializes the display, draws a logo
and turns on the backlight](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/loader_nvm.c#L1575-L1604)
before [loading the kernel and ramdisk](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/loader_nvm.c#L1699-L1711).
A Linux application cannot overlap that earlier work.

The [panel probe](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/drivers/video/sprd/sprd_panel.c#L120-L160)
tries candidates in sequence. For [NT35532](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/drivers/video/sprd/lcd/lcd_nt35532_truly_mipi_fhd.c#L569-L663),
power and reset request 70 ms of delays, then the two final display commands
request 120 and 20 ms. A successful ID can require another 50 ms of bias setup.
That totals **210 or 260 ms of requested delays** for this candidate alone.
A failed ID still costs 70 ms plus 5 ms to drop reset before the next probe.
Command transfer, logo I/O and [PWM backlight control](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/board/spreadtrum/sp9863a_1h10/sprd_bl.c#L38-L59)
are additional work. These numbers apply only to that example.

## What the Linux 4.14.199 donor assumes

The example bootloader [passes the panel name](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/sprd_fdt_support.c#L927-L943).
The Motorola donor accepts [`lcd_name`](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L68-L76)
or a [device tree override](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L1133-L1150).
Its [first DSI enable](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_dsi.c#L135-L195) returns before preparing
and enabling the panel. [Probe](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L1179-L1217) still
depends on the backlight and regulator. The [two-second panel check](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L1257-L1270)
is scheduled asynchronously. Do not count it as a two-second startup wait.

When Linux does fully initialize the reference NT35532, it requests
[5 + 5 ms for the rails](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L174-L205)
([default delay](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L1059-L1063)),
[30 ms for reset](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/lcd/lcd_nt35532_truly_mipi_fhd.dtsi#L29-L32)
and [120 + 10 ms for commands](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/lcd/lcd_nt35532_truly_mipi_fhd.dtsi#L582-L584).
The [driver](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L112-L124) sleeps according to the
[second byte](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.h#L54-L59). These 170 ms belong to a
different initialization path. Adding them to the firmware example would
double-count setup if the panel stayed active. The [720 × 1280 surface](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/sp9863a-1h10_go_32b-overlay.dts#L240-L247)
can be a [separate logical mode](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/gpu/drm/sprd/sprd_panel.c#L327-L371)
over a [1080 × 1920 panel](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/arch/arm/boot/dts/lcd/lcd_nt35532_truly_mipi_fhd.dtsi#L597-L609).

## Who owns the boot image on the 5.15.149 reference board?

The [ARM32 Go overlay](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sp9863a-1h10-go_32b-overlay.dts#L339-L369)
assigns the display controller a reserved logo area of 8,294,400 bytes and
sets a 720 × 1280 logical surface. At four bytes per pixel and tight pitch
the area could hold two such surfaces with 921,600 bytes left, or a single
1080 × 1920 surface. Its size alone establishes neither the active scanout
nor a safe second buffer. Check address, format, pitch and actual extent
before using any inherited pixels.

The [DSI driver](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/sprd_disp/sprd_dsi.c#L818-L835)
starts with the link marked enabled. Its [enable path](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/sprd_disp/sprd_dsi.c#L134-L159)
can skip repeating the panel power sequence. Separately, the display driver
[records the reserved range](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/sprd_disp/sprd_dpu.c#L521-L544)
and can [return its pages to Linux during framebuffer cleanup](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/sprd_disp/sprd_dpu.c#L57-L118).
An early instrument must stop writing and the controller must stop fetching
those pages before reclamation. Keep code, stacks and control data separate.
A lit panel does not prove that Linux has reserved the underlying memory.
The [virtual handoff](../../kernel/experiments/handoff/README.md) keeps
scanout permanently outside the Linux allocator and cannot test that release.

## First physical measurements

1. Film the power button and screen together from full power off. Record
   first light, logo, first legible live reading and response to tilt separately.
2. If available, correlate firmware traces with that recording. The example
   logs `lcd start init time`, `lcd init consume` and `backlight on time`.
   Its U-Boot timer [starts at board_init_r](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/board_r.c#L944-L952)
   and [logs elapsed time before Linux entry](https://github.com/deadman96385/jingpad_android_bsp/blob/e2ae454a203619b297a8711633516ee729811526/bootloader/u-boot15/common/loader/loader_common.c#L424-L449).
   Neither timestamp establishes the physical power edge.
3. Identify the actual panel, power state at handoff and supported display
   modes. Measure kernel entry, PID 1, first fresh sample, first modeset and
   visible output. Check whether sensor startup overlaps display setup.
   Compare repeated cold starts with and without logo I/O only after
   confirming that panel initialization and the recovery route survive.
