// SPDX-License-Identifier: GPL-2.0-only
/* A marker from inside the test kernel. Never waits for the other CPU. */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/printk.h>
#include <linux/string.h>
#include "mailbox.h"

static unsigned mode __initdata;
static struct mailbox __iomem *control __initdata;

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

static int __init before_userspace(void)
{
    if (control) {
        pr_info("accel before_userspace_changes %u\n", readl(&control->changes));
        iounmap(control);
    }
    return 0;
}
late_initcall_sync(before_userspace);
