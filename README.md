# cheap-phone-os

A native Linux boot experiment for inexpensive phones, with separate AOSP
mirrors for source and hardware research.

## Choose the first program

One Linux ramdisk boots directly to any of three [native programs](instruments/accelerometer/README.md).
Add one option to the kernel command line. No rebuild or launcher scan is needed.

| Option | What runs |
| --- | --- |
| `cheap.first=accelerometer` | Live instrument. The virtual test supplies a replay sensor. |
| `cheap.first=fastchat` | Touch keyboard and editable in-memory draft. |
| `cheap.first=material-files` | Read-only folder navigation and text preview. Use `cheap.files=vda` with a designated public ext2 test volume. |

Use `cheap.first=home` to choose by touch at startup.
Swipe up for Home, swipe horizontally between cards and tap to open.
An omitted choice keeps the previous Accelerometer default. An unrecognized
or duplicate choice opens Home. Only the selected renderer starts.

PID 1 keeps the display open and handles touch. The three native front ends
run without Android, network access or a shared C runtime. The FastChat and
Material Files programs cover early interaction only. They do not execute
Android APKs or access private storage.

The ARM tests boot virtual hardware. [Firmware and physical display startup](hardware/miro-a1/display-startup.md)
remain unmeasured on the MIRO A1.

## Kernel experiments

[Three boot experiments and measured results](kernel/experiments/README.md)
cover kernel trimming with Binder retained, overlapping input initialization,
and Accelerometer on bare ARM followed by Linux on the same virtual display.
The [Genode PinePhone comparison](kernel/experiments/pinephone.md) traces
shared controls to preserve on the 1H10 reference platform.

## Upstream

Canonical source:

- manifest: `https://android.googlesource.com/platform/manifest`
- tracking branch: `android-latest-release`
- current platform branch: `android17-release`

GitHub mirror branches in this repository:

- `upstream-manifest` — exact imported history of Google's `android-latest-release` manifest branch
- `cheap-phone-manifest` — the same manifest with the AOSP component remote made absolute so this GitHub repository can be used directly as a Repo manifest source

AOSP is a collection of Git repositories rather than one repository. This repository is the controlling root for the tree; the manifest remains the authoritative inventory of upstream component repositories.

See [AOSP-INTAKE.md](AOSP-INTAKE.md) for the complete acquisition scope, subsystem checklist, single-human product boundaries, device-specific inputs, and acceptance gates. Source preservation and the software installed on the phone are separate decisions; current upstream tracking is not a claim of MIRO hardware compatibility.

See [SOURCES.md](SOURCES.md) for the high-value Android layers and [MIRROR.md](MIRROR.md) for the breadth-first mirror policy. [MIRRORS.tsv](MIRRORS.tsv) is the seed inventory of source families whose branch and tag histories should be preserved here. See [DESIGN-SOURCES.md](DESIGN-SOURCES.md) for the roles of Linux, BSDs, xv6, embedded systems, Plan 9, MINIX, Android and vendor sources. The current physical MIRO bring-up map is in [hardware/miro-a1/STATUS.md](hardware/miro-a1/STATUS.md). The [MIRO C67 model/platform dossier](hardware/miro-c67/README.md) records the newer Helio G36 target separately; its physical board/ABI receipt is still pending.

## Get the complete upstream tree

```sh
sh _/sync-upstream
```

The script initializes from this repository's `cheap-phone-manifest` branch and synchronizes every AOSP component selected by that manifest from Google's canonical Git service.

## Mirror source families

To import every branch and tag from the currently inventoried source-family repositories into namespaced refs in this repository:

```sh
sh _/mirror-sources
```

The default target is this checkout's push URL for `origin`. Set `MIRROR_TARGET_URL` to another writable Git remote when testing.

## Mirror policy

Do not treat the manifest repository alone as the operating system, and do not treat one downstream as the single answer. Preserve as many technically viable public implementations as practical, including historically useful implementations that answer a distinct design or device-support question. Keep repository identity, history, licenses, provenance, and physical-device evidence boundaries explicit. Cheap-phone-specific work belongs on explicit branches or overlays so source families can continue to be reconciled cleanly.
