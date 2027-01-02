# First accelerometer sample on the MIRO A1

The [physical Android 14 test](https://github.com/Ashtray-Archer/utilities-android-phone-user/issues/43#issuecomment-5712003611)
read Silan `acc_sc7a20` through native `libandroid` on ARMv7 Linux 5.15.149.
Android reported 0.0096 m/s² resolution and a 5 ms minimum sampling interval.
Neither figure measures the delay from power-on to the first sample.
The [second A1](https://github.com/Ashtray-Archer/utilities-android-phone-user/issues/43#issuecomment-5849110264)
advertised calibrated, uncalibrated and wake-up variants.
The active kernel driver and first pre-Android reading remain unverified.

## Which device supplies the data?

A public [5.15.149 tree](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/Makefile#L1-L5) pairs the
[ARM32 1H10 Go overlay](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/Makefile#L1504-L1509) with a
[base tree](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sp9863a-base.dts#L8-L14) containing a
[Spreadtrum sensor hub](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sp9863a-mach.dtsi#L144-L146).
The [SharkL3 configuration](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/configs/sprd_sharkl3.fragment#L429-L438)
selects the hub as a module. Its [driver](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L1382-L1389)
defaults to the [PM_SYS communication channel](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/arch/arm/boot/dts/sc9863a-modem.dtsi#L271-L291).
That channel matters even if cellular service starts later.
This is a reference board. An [older configuration](https://github.com/jingpad-bsp/device_sprd_sharkl3/blob/5a689748ff5951ab1cdf6932b3145c330f6bc2d6/s9863a1h10_go_32b/BoardConfig.mk#L293-L303)
with the same product name selects an ICM20600. Even the vendor's separate
[SC7A20 example](https://github.com/jingpad-bsp/vendor_sprd_modules_sensors/blob/c853c4cceab6f0360921e9cbfc34377cf28a6729/libsensorhub/ConfigSensor/accelerometer/accelerometer_sc7a20.cpp#L116-L127)
specifies 0.038326 resolution at 8 g. Stock scale and mounting need independent evidence.

The first discriminator is the stock device tree and the bound driver of each
Industrial I/O (IIO) device. A direct route needs a sensor bound to the host
bus. A hub route needs the sensor mapped to a handle on the shared stream.
The name `sprd-sensor` alone leaves the protocol ambiguous. Directory entries
under [`/sys/class/sprd_sensorhub/sensor_hub/`](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L1304-L1319)
distinguish two candidates without triggering reads that alter driver state.
An inaccessible directory leaves the route unknown.

| Donor | Distinctive entries | What starts the hub protocol |
| --- | --- | --- |
| [4.14.199](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L2540-L2556) | `op_download`, `raw_data_acc` | [Reading op_download](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L1116-L1159) checks firmware and triggers downloads. The [seven 200 ms waits](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L787-L824) belong to this path. |
| [5.15.149](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L1078-L1097) | `sensorlist`, `virtual_handle` | A successful [version read](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L759-L791) in boot mode enters normal mode and queues clock synchronization. |

## Timing the 5.15.149 candidate

The [first request](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L304-L335) wakes the reader threads.
The [100 ms reply timeout](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.h#L15-L23) permits an immediate reply.
A missing endpoint can cost more than the whole boot budget. The
[send loop](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L75-L113) sleeps 100 ms on each `ENODEV`
and breaks after the eleventh failure. The useful measurement is when the
PM_SYS channel first accepts a request, alongside display startup.

The [transport](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/modem/sipc/sbuf.c#L816-L831)
returns `ENODEV` for two different conditions. The channel may not exist yet,
or it may still be negotiating. Trace channel creation and the
[ready transition](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/modem/sipc/sbuf.c#L583-L599)
separately. On this host path, a ready event could wake a pending sender.
[Registration](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/unisoc_platform/modem/sipc/sbuf.c#L1293-L1338)
requires an existing channel, replaces a single handler, and reports
`READ` when already ready. Preserve any owner and recheck status when
arming the wait. Even a ready channel still needs a valid sensor reply.
Only repeated failures incur all eleven sleeps.

The [sensor list](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L865-L899) queries the hub for the count and
[binary descriptors](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.h#L164-L178) including name, vendor, handle,
range and resolution. [Batch and enable](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L501-L567) reject early
requests with `EAGAIN`. The [driver](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L266-L277) places a
[packed event](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.h#L268-L280) in a [40-byte IIO record](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_common.h#L35-L36).
The handle starts at byte 1, six floats at byte 3 and the timestamp at byte 27.
The [older HAL](https://github.com/jingpad-bsp/vendor_sprd_modules_sensors/blob/c853c4cceab6f0360921e9cbfc34377cf28a6729/libsensorhub/SensorCmdSync.h#L64-L111) expects a length byte before
the handle. Reusing its decoder would misalign the axes.

Physical acceptance requires a verified A1 driver and firmware, a calibrated
handle, correct signs and units through known tilts, and a sample timestamp
checked against the boot clock. The [clock exchange](https://github.com/tickernelz/android_kernel_meizu_ums9230/blob/fb003f799f1cbc7e498835f3e67c0757ee558d41/drivers/iio/sprd_hub/shub_core.c#L381-L409)
itself depends on firmware version. A cold-start trace must relate that
sample to the power edge and first visible numbers. The [host sleep test](../../kernel/experiments/accelerometer/README.md)
and [virtual replay](../../instruments/accelerometer/README.md) cannot establish
either interval. The one-second result remains unknown.
