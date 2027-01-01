# Sensor hub waits before the first reading

The [Linux 4.14.199 donor](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L787-L824)
requests 200 ms of sleep after each of seven sensor classes. This happens
even when the class has no firmware names to try. The [download path](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L1116-L1159)
runs when a client reads `op_download`. Merely compiling or booting the
driver does not trigger these waits.

The optional [patch](skip-empty-slots.patch) moves each wait to the end
of the candidate loop and requests it only when that class tried at least
one nonempty name. A missing file, rejected command or exhausted retry
still incurs the wait. All configured classes retain their order. The
patch leaves candidate selection, retries and calibration intact.

| Configured classes | Original requested sleeps | Experimental requested sleeps |
| --- | ---: | ---: |
| Accelerometer only | 1,400 ms | 200 ms |
| Accelerometer, light, proximity | 1,400 ms | 600 ms |
| All seven | 1,400 ms | 1,400 ms |

These sums cover the post-class waits alone. An empty list means no
configured name. It says nothing about physical sensor presence. The
experiment does not remove devices from the configuration.

## Host check

Run `python3 /path/to/test_slots.py /path/to/shub_core.c` with the original
file from the [pinned checkout](../../BRINGUP.md), GNU patch and a host C
compiler. The test verifies the source digest, applies the patch in a
temporary copy and compiles both versions of `request_send_firmware` and
`shub_download_opcode`. Kernel I/O and sleep calls produce a trace. For
each class it tests null, empty and populated names, covering all 2,187
combinations across seven classes. Six scenarios exercise success, missing
files, command rejection, last-retry success, exhausted retries and a second
candidate. The check compares order, requested sleeps and calibration bytes.

## Physical limit

This experiment sits outside the stage-0 patch directory. Keep it confined
to a separate donor build until the actual A1 hub, firmware, calibration,
configured names and timing constraints are known. Verify readiness of
every configured class and repeated cold starts before changing defaults.
The [stock A1 receipt](https://github.com/Ashtray-Archer/utilities-android-phone-user/issues/43#issuecomment-5712003611)
records Android sensor events on Linux 5.15.149. Neither that receipt nor
the simulated calls establish a boot-time saving on the A1. The donor's
[`raw_data_acc`](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/iio/sprd_hub/shub_core.c#L2065-L2087)
exposes status and three unsigned words without a measurement timestamp or
scale. Those words alone cannot certify a fresh, correctly scaled reading.
