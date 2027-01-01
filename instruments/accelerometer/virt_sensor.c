// SPDX-License-Identifier: GPL-2.0-only
/* QEMU kernel fixture only. No simulated data in the instrument or initramfs. */
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/miscdevice.h>
#include <linux/ktime.h>
#include <linux/printk.h>
#include <linux/timekeeping.h>
#include <linux/uaccess.h>

static bool unplugged;
static int __init unplug(char *unused)
{
    unplugged = true;
    return 1;
}
__setup("test.no_accelerometer", unplug);

/* Fault injection only. Keep the node openable but withhold data past the
 * instrument's one-second diagnostic. This is not an A1 startup estimate. */
static bool late;
static int __init delay_first_sample(char *unused)
{
    late = true;
    return 1;
}
__setup("test.late_accelerometer", delay_first_sample);

/* Keep the ordinary expiry fixture intact. The separate display probe
 * alternates three known poses long enough to exercise both buffers. */
static bool sequence;
static int __init display_sequence(char *unused)
{
    sequence = true;
    return 1;
}
__setup("test.display", display_sequence);

static ssize_t replay(struct file *file, char __user *out, size_t size, loff_t *pos)
{
    static u64 start, last;
    u64 now = ktime_get_boottime_ns();
    /* Rounded from the recorded A1 reading in utilities-android-phone-user
     * issue 43 (comment 5712003611). Subsequent poses are synthetic. */
    struct {
        u64 boottime_ns;
        s32 micro[3];
        u32 format;
    } sample = { now, { -8950801, -1893600, -3331200 }, 0x31434341 };
    u64 age;

    if (size < sizeof(sample))
        return -EINVAL;
    if (!start) {
        start = now;
        if (late)
            pr_info("accel first_read_ns %llu\n", start);
    }
    if (now - last < 5000000ULL)
        return -EAGAIN;
    last = now;
    age = now - start;
    if (late) {
        if (age < 1500000000ULL)
            return -EAGAIN;
        age -= 1500000000ULL;
    }
    if (sequence) {
        unsigned int pose = age >= 4000000000ULL ? 2 : (u32)age / 500000000U % 3;
        if (pose)
            sample.micro[1] = 0;
        if (pose == 1) {
            sample.micro[0] = 0;
            sample.micro[2] = 9806650;
        } else if (pose == 2) {
            sample.micro[0] = 9806650;
            sample.micro[2] = 0;
        }
    } else if (age >= 2000000000ULL && age < 4000000000ULL) {
        sample.micro[0] = sample.micro[1] = 0;
        sample.micro[2] = 9806650;
    } else if (age >= 4000000000ULL && age < 5500000000ULL) {
        return -EAGAIN; /* Unplug while visible. The old frame must expire. */
    } else if (age >= 5500000000ULL) {
        sample.micro[0] = 9806650;
        sample.micro[1] = sample.micro[2] = 0;
    }
    if (copy_to_user(out, &sample, sizeof(sample)))
        return -EFAULT;
    return sizeof(sample);
}

static const struct file_operations sensor_ops = { .read = replay };
static struct miscdevice sensor = {
    .minor = MISC_DYNAMIC_MINOR, .name = "accelerometer", .fops = &sensor_ops,
};

static int __init register_replay_sensor(void)
{
    return unplugged ? 0 : misc_register(&sensor);
}
device_initcall(register_replay_sensor);
