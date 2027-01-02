// SPDX-License-Identifier: GPL-2.0-only
/* QEMU only. Boot Linux on CPU 0, then let it reclaim the instrument CPU. */
#include <linux/cpu.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/io.h>
#include <linux/ktime.h>
#include <linux/miscdevice.h>
#include <linux/printk.h>
#include <linux/psci.h>
#include <linux/smp.h>
#include <linux/string.h>
#include <linux/timekeeping.h>
#include <linux/workqueue.h>
#include <uapi/linux/psci.h>
#include <asm/smp_plat.h>
#include "mailbox.h"

static unsigned mode __initdata;
static struct mailbox __iomem *control;
static unsigned long deadline;
static atomic_t requested = ATOMIC_INIT(0);

static int __init enable_overlap(char *option)
{
    if (!strcmp(option, "change"))
        mode = UPDATE_POSES;
    else if (!strcmp(option, "drop"))
        mode = DROP_SOURCE;
    return 1;
}
__setup("test.overlap=", enable_overlap);

static int __init allow_changes(void)
{
    if (!mode)
        return 0;
    if (!cpu_present(1) || cpu_online(1) || !psci_ops.affinity_info ||
        psci_ops.affinity_info(cpu_logical_map(1), 0) != PSCI_0_2_AFFINITY_LEVEL_ON)
        return -ENODEV;
    control = ioremap(MAILBOX_ADDRESS, MAILBOX_BYTES);
    if (!control)
        return -ENOMEM;
    if (readl(&control->ready) != INSTRUMENT_READY || readl(&control->changes)) {
        pr_err("instrument mailbox not ready\n");
        iounmap(control);
        control = NULL;
        return -EINVAL;
    }
    writel(mode, &control->mode);
    pr_info("accel linux_signal %u\n", mode);
    return 0;
}
postcore_initcall(allow_changes);

/* A successful hotplug return alone would not prove execution here. */
static void identify_cpu(void *out)
{
    *(u32 *)out = read_cpuid_mpidr() & MPIDR_HWID_BITMASK;
}

static void reclaim(struct work_struct *work);
static DECLARE_DELAYED_WORK(reclaim_work, reclaim);

static void reclaim(struct work_struct *work)
{
    u32 observed = ~0U;
    u32 target = cpu_logical_map(1);
    int state = psci_ops.affinity_info(target, 0);
    u64 observed_at = ktime_get_boottime_ns(), confirmed_at;

    /* The worker's display acknowledgment precedes its CPU_OFF call. */
    if (state == PSCI_0_2_AFFINITY_LEVEL_ON) {
        if (time_before(jiffies, deadline))
            schedule_delayed_work(&reclaim_work, 1);
        else
            pr_info("accel core_still_on_ns %llu\n", observed_at);
        return;
    }
    if (state != PSCI_0_2_AFFINITY_LEVEL_OFF || cpu_online(1) ||
        !get_cpu_device(1))
        goto failed;
    if (add_cpu(1) || !cpu_online(1) || num_online_cpus() != 2 ||
        smp_call_function_single(1, identify_cpu, &observed, 1) || observed != target)
        goto failed;
    confirmed_at = ktime_get_boottime_ns();
    pr_info("accel core_off_seen_ns %llu\n", observed_at);
    pr_info("accel core_linux_mpidr %u\n", observed);
    pr_info("accel core_linux_ns %llu\n", confirmed_at);
    return;
failed:
    pr_err("accel reclaim_failed %llu\n", ktime_get_boottime_ns());
}

static int request_reclaim(struct inode *inode, struct file *file)
{
    unsigned method = readl(&control->method);

    if (readl(&control->request) != LINUX_OWNS || readl(&control->fault) ||
        (method != STATIC_SCANOUT && method != FLIP_SCANOUT) ||
        readl(&control->stopped) != (method == STATIC_SCANOUT ? WRITER_STOPPED : FLIP_DONE))
        return -EINVAL;
    if (atomic_xchg(&requested, 1))
        return -EBUSY;
    deadline = jiffies + HZ;
    schedule_delayed_work(&reclaim_work, 0);
    return 0;
}

static const struct file_operations reclaim_ops = { .open = request_reclaim };
static struct miscdevice doorbell = {
    .minor = MISC_DYNAMIC_MINOR, .name = "return-core", .fops = &reclaim_ops,
};

static int __init before_userspace(void)
{
    if (!control)
        return 0;
    pr_info("accel before_userspace_changes %u\n", readl(&control->changes));
    return misc_register(&doorbell);
}
late_initcall_sync(before_userspace);
