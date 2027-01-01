# Let a first program draw while Linux loads input

The virtual Linux 5.15.149 kernel builds virtio_input as a real module.
The ordinary first-program build remains unchanged. The experimental init
forks the same loader before starting a renderer in both cases. In the
serial control it waits for that child. In the overlap case it immediately
continues. Only the fixed module in the test ramdisk can be loaded. No phone
driver or Binder setting changes.

The [workflow](../../../.github/workflows/modular-input.yml) builds that
kernel and runs the existing apps with a read-only expendable disk. Each
comparison uses the same image, input hardware, renderer and module. Four
rounds alternate which member of the pair runs first. Repeat with zero
added wait and with a synthetic 10 ms plus 200 ms settle before module
loading. The [donor FocalTech reset settings](https://github.com/MotorolaMobilityLLC/kernel-sprd/blob/c4e610cd833c47f08969678fa58f9bfcb57bd3a5/drivers/input/touchscreen/adaptive-ts/vendors/ats_focaltech.c#L440-L460)
motivate the delays. There is no physical reset in this experiment.
A separate boot omits the module and requires FastChat pixels with no input claim.

All 48 paired boots require an exact pixel match for the selected program,
a single display acquisition, an opened input device and a successful swipe
to the correct Home card. The guest times start at PID 1. Frame and input
readiness is the later of the first renderer acknowledgement and the first
recognized device open. The successful swipe is injected only after both
are observed. The swipe-to-Home interval starts at gesture recognition.
Host times additionally include monitor traffic and display capture.
Compare the columns of `modular.tsv` separately. A picture can precede a
working input device. Neither observation establishes a physical A1 time.

On the A1, establish which clocks, rails and reset lines touch shares with
the panel before separating their startup. Keep actual reset delays intact.
The virtual tablet tests Linux registration and discovery, not that wiring.
For a real device measure the first accepted key in FastChat and the first
opened file in Material Files as well as the swipe.
