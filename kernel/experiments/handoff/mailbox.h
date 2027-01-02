/* QEMU virt only. No memory in this region belongs to Linux's allocator.
 * Each field has one writer. Use aligned words even on 32-bit ARM. */
#ifndef VIRTUAL_INSTRUMENT_MAILBOX_H
#define VIRTUAL_INSTRUMENT_MAILBOX_H
#define PIXEL_ADDRESS 0x4e000000u
#define VIDEO_BYTES (720u * 1280u * 4u)
#define MAILBOX_ADDRESS (PIXEL_ADDRESS + VIDEO_BYTES)
#define MAILBOX_BYTES 4096u
#define INSTRUMENT_READY 0x41434331u
#define LINUX_REQUEST 0x4c4e5851u
#define LINUX_CANCELLED 0x43414e43u
#define LINUX_OWNS 0x4f574e53u
#define WRITER_STOPPED 0x53544f50u
#define FLIP_DONE 0x464c4950u
enum scanout_method { STATIC_SCANOUT = 1, FLIP_SCANOUT = 2 };
enum boot_mode { PRE_KERNEL, UPDATE_POSES, DROP_SOURCE };

struct mailbox {
    unsigned ready;       /* CPU 1 has published the first image */
    unsigned mode;        /* Linux initcall authorizes the first pose change */
    unsigned changes;     /* changed poses published after the Linux signal */
    unsigned blanks;      /* expired frames */
    unsigned request;     /* PID 1 requests, then accepts or cancels */
    unsigned stopped;     /* CPU 1 quiescent pending Linux decision */
    unsigned fault;
    unsigned first_tick, kernel_seen_tick, changed_tick, release_tick, hz;
    unsigned method;      /* fixed visible address or virtual page flip */
};
_Static_assert(sizeof(unsigned) == 4 && sizeof(struct mailbox) <= MAILBOX_BYTES,
               "QEMU mailbox layout");
#endif
