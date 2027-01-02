/* Only the virtual board uses this CPU split, RAM layout and timer. */
#include "live.h"
#include "screen.h"
#include "sys.h"
#include "../prelinux/platform.h"
#include "mailbox.h"

/* QEMU loader supplies a 16-byte record decoded from the original DTB.
 * The ELF is identical for both emulated PSCI methods. */
struct cpu_plan { unsigned magic, smc, target, park; };
static const volatile struct cpu_plan *const plan = (const volatile struct cpu_plan *)0x48000000;
enum { PSCI_VERSION = 0x84000000u, CPU_ON = 0x84000003u, AFFINITY_INFO = 0x84000004u };
unsigned firmware_call(unsigned function, unsigned target, unsigned argument, unsigned smc);
void worker_entry(void);

static int expected_cpu(unsigned affinity, unsigned smc)
{
    unsigned mpidr, cpsr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    /* These modes are properties of our two virt machines, not of PSCI. */
    return (mpidr & 0xffffff) == affinity && (cpsr & 31) == (smc ? 0x1a : 0x13);
}

void enter_linux(void) __attribute__((noreturn));
static volatile struct mailbox *const box = (volatile struct mailbox *)MAILBOX_ADDRESS;
static volatile unsigned *const display = (volatile unsigned *)PIXEL_ADDRESS;
#ifdef REPOINT
enum { method = FLIP_SCANOUT, slots = 2 };
#else
enum { method = STATIC_SCANOUT, slots = 1 };
#endif
static unsigned surface[slots][VIDEO_BYTES / 4] __attribute__((aligned(4096)));
static unsigned back;
static unsigned frequency;

static void fence(void) { __asm__ volatile("dsb sy" ::: "memory"); }

static uint64_t ticks(void)
{
    uint64_t t;
    __asm__ volatile("isb\n mrrc p15, 0, %Q0, %R0, c14" : "=r"(t) :: "memory");
    return t;
}

uint64_t now_ns(void)
{
    uint64_t t = ticks();
    return (t / frequency) * 1000000000u + ((t % frequency) * 1000000000u) / frequency;
}

struct surface screen_back(void)
{
    return (struct surface){surface[back], 720};
}

int screen_submit(uint64_t timestamp)
{
    uint64_t now = now_ns();
    if (!timestamp || timestamp > now || now - timestamp >= MAX_AGE_NS)
        return -1;
#ifdef REPOINT
    if (!publish(surface[back]))
        return 0;
    back ^= 1;
#else
    for (unsigned i = 0; i < VIDEO_BYTES / 4; ++i)
        display[i] = surface[back][i];
#endif
    fence();
    if (now_ns() - timestamp >= MAX_AGE_NS) {
        screen_clear_reading();
        return 0;
    }
    return 1;
}

int screen_clear_reading(void)
{
#ifdef REPOINT
    for (unsigned i = 0; i < VIDEO_BYTES / 4; ++i)
        surface[back][i] = 0xff181818;
    if (!publish(surface[back]))
        return 0;
    back ^= 1;
#else
    for (unsigned i = 0; i < VIDEO_BYTES / 4; ++i)
        display[i] = 0xff181818;
#endif
    fence();
    ++box->blanks;
    return 1;
}

/* Use the same three known acceleration vectors as the host oracle. The
 * clock keeps advancing during rendering, host captures and Linux startup. */
static enum action sample(struct live *state, unsigned pose)
{
    static const int32_t poses[][3] = {
        {-8950801, -1893600, -3331200}, {0, 0, 9806650}, {9806650, 0, 0}
    };
    struct sample reading = { .format = FORMAT_ACC1 };
    for (unsigned i = 0; i < 3; ++i)
        reading.micro[i] = poses[pose][i];
    reading.boottime_ns = now_ns();
    return update(state, &reading);
}

void instrument_worker(unsigned context)
{
    if (context != plan->smc || !expected_cpu(plan->target, context)) {
        box->fault = 5;
        return;
    }
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(frequency));
    if (!frequency || frequency > 1000000000u) {
        box->fault = 1;
        return;
    }
    struct live state = {0};
    if (sample(&state, 0) != PRESENTED) {
        box->fault = 2;
        return;
    }
#ifndef REPOINT
    if (!publish((unsigned *)display)) {
        box->fault = 2;
        return;
    }
#endif
    box->first_tick = (unsigned)ticks();
    box->hz = frequency;
    box->method = method;
    fence();
    box->ready = INSTRUMENT_READY;
    fence();

    unsigned mode = PRE_KERNEL, pose = 0;
    uint64_t next_sample = 0, next_change = 0;
    for (;;) {
        if (box->request) {
            /* Never race the first Linux copy. Only a permanent refusal by
             * PID 1 gives this worker permission to erase the last reading. */
            fence();
            if (box->request == LINUX_REQUEST) {
                box->release_tick = (unsigned)ticks();
                fence();
                box->stopped = WRITER_STOPPED;
                fence();
                while (box->request == LINUX_REQUEST) { }
            }
            fence();
            if (box->request == LINUX_CANCELLED) {
                screen_clear_reading();
            }
#ifdef REPOINT
            /* PID 1 finished filling its own invisible framebuffer before
             * granting this final address switch. No worker writes to it. */
            else if (box->request == LINUX_OWNS) {
                if (!publish((unsigned *)display)) {
                    screen_clear_reading();
                    box->fault = 4;
                    return;
                }
                fence();
                box->stopped = FLIP_DONE;
            }
#endif
            /* Fault injection after the same successful display handoff.
             * WFI leaves the CPU powered, unlike a successful CPU_OFF. */
            if (plan->park && box->request == LINUX_OWNS)
                for (;;)
                    __asm__ volatile("wfi");
            return;
        }
        uint64_t now = now_ns();
        if (!mode && box->mode) {
            mode = box->mode;
            fence();
            box->kernel_seen_tick = (unsigned)ticks();
            pose = 1;
            next_sample = 0;
            next_change = now + 120000000u;
        }
        if (now < next_sample)
            continue;
        next_sample = now + 5000000u;
        if (mode == UPDATE_POSES && now >= next_change) {
            pose = pose == 1 ? 2 : 1;
            next_change = now + 120000000u;
        }
        /* A dropout begins only after the flat frame made it to scanout. */
        enum action result = mode == DROP_SOURCE && box->changes
            ? update(&state, 0) : sample(&state, pose);
        if (result == PRESENTED && mode) {
            if (!box->changes)
                box->changed_tick = (unsigned)ticks();
            fence();
            ++box->changes;
        }
        if (result == DISPLAY_FAILED) {
            box->fault = 3;
            return;
        }
    }
}

/* This processor alone uses the UART and enters Linux. */
void replay(void)
{
    unsigned smc = plan->smc, target = plan->target;
    if (plan->magic != 0x31435043 || plan->park > 1 || smc > 1 || !target || target > 0xffffff ||
        !expected_cpu(0, smc))
        fatal();
    unsigned version = firmware_call(PSCI_VERSION, 0, 0, smc);
    if (version < 2 || version > 0x7fffffff ||
        firmware_call(AFFINITY_INFO, target, 0, smc) != 1 ||
        firmware_call(CPU_ON, target, (uintptr_t)worker_entry, smc))
        fatal();
    unsigned hz;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(hz));
    uint64_t start = ticks();
    while (box->ready != INSTRUMENT_READY)
        if (box->fault || !hz || ticks() - start >= hz)
            fatal();
    fence();
    if (firmware_call(AFFINITY_INFO, target, 0, smc) != 0)
        fatal();
    checkpoint(smc ? "smc running" : "hvc running", 0);
    enter_linux();
}
