"""Exercise both donor functions with host stubs, without modifying the checkout."""

import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
DRIVER = Path("drivers/iio/sprd_hub/shub_core.c")
ORIGINAL_SHA256 = "b1dbacf1439f040f8f806644112dda7a992bc469a609d73c4da3411ea8806bd2"

# Use the donor's candidate lists, calibration storage, full request loop and
# complete scheduler. Replace only their dependencies on kernel/hardware APIs.
STUBS = r"""
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SENSOR_ACCELEROMETER, SENSOR_GYROSCOPE, SENSOR_GEOMAGNETIC_FIELD,
       SENSOR_LIGHT, SENSOR_PROXIMITY, SENSOR_PRESSURE, SENSOR_COLOR_TEMP,
       SENSOR_TYPE_CALIBRATION_CFG };
enum { SHUB_DOWNLOAD_OPCODE_SUBTYPE, SHUB_DOWNLOAD_CALIBRATION_SUBTYPE };
enum { SUCCESS, MISSING, REJECT, RETRY_OK, EXHAUST, FALLBACK, CASES };
static int scenario, slot, attempts;
struct shub_data { int unused; };
struct file { loff_t f_pos; };
struct fwshub_head { int unused; };
struct iic_unit { int unused; };
#define module_param(...)
#define module_param_array(...)
#define __user
#define RESPONSE_TIMEOUT (-ETIMEDOUT)
#define kzalloc(n, flags) calloc(1, n)
#define kmalloc(n, flags) malloc(n)
#define kfree free
#define dev_info(dev, ...) log_info(__VA_ARGS__)
#define dev_warn(...) ((void)0)
#define dev_err(...) ((void)0)
#define filp_open(name, flags, mode) open_stub()
#define IS_ERR(p) (!(p))
#define get_file_size(f) 8
#define kernel_read(f, dst, n, pos) ((void)(pos), memset(dst, 'a' + slot, n))
#define filp_close(...)
#define get_sensor_info(firms, type, index) putchar('s')

static void log_info(const char *format, ...)
{
    if (strstr(format, "sensor_type = %d start")) {
        va_list args;
        va_start(args, format);
        (void)va_arg(args, const char *);
        slot = va_arg(args, int);
        va_end(args);
        attempts = 0;
        putchar('A' + slot);
    }
}
static struct file *open_stub(void)
{
    static struct file f;
    putchar('f');
    return scenario == MISSING ? NULL : &f;
}
static void msleep(int delay)
{
    assert(delay == 200);
    putchar('w');
}
static int shub_send_command(struct shub_data *sensor, int type, int command,
                             const char *data, int size)
{
    (void)sensor;
    if (command == SHUB_DOWNLOAD_CALIBRATION_SUBTYPE) {
        assert(type == SENSOR_TYPE_CALIBRATION_CFG);
        putchar('=');
        for (int i = 0; i < size; ++i)
            printf("%02x", (unsigned char)data[i]);
        return 0;
    }
    assert(type == slot && command == SHUB_DOWNLOAD_OPCODE_SUBTYPE);
    putchar('o');
    ++attempts;
    if (scenario == EXHAUST || (scenario == RETRY_OK && attempts < 10))
        return RESPONSE_TIMEOUT;
    return scenario == REJECT || (scenario == FALLBACK && attempts == 1) ? -EIO : 0;
}
"""

MAIN = r"""
int main(void)
{
    struct shub_data sensor = {0};
    char **lists[] = {acc_firms, gryo_firms, mag_firms, light_firms,
                     prox_firms, pressure_firms, color_temp_firms};
    struct sensor_cali_info *calibration[] = {
        &acc_cali_info, &gyro_cali_info, &mag_cali_info, &light_cali_info,
        &prox_cali_info, &pressure_cali_info, &color_temp_cali_info
    };
    for (scenario = 0; scenario < CASES; ++scenario) {
        for (int mask = 0; mask < 2187; ++mask) {
            int digits = mask;
            for (int i = 0; i < 7; ++i, digits /= 3) {
                /* Independent cold boots start with zeroed static storage. */
                *calibration[i] = (struct sensor_cali_info){0};
                lists[i][0] = digits % 3 == 0 ? NULL : digits % 3 == 1 ? "" : "part";
                lists[i][1] = scenario == FALLBACK ? "second" : NULL;
            }
            assert(shub_download_opcode(&sensor) == 0);
            putchar('\n');
        }
    }
    return 0;
}
"""


def run(source, work):
    declarations = source.index("#define MAX_COMPATIBLE_SENSORS")
    end = source.index("\n", source.index("static struct sensor_cali_info color_temp_cali_info;"))
    helper = source.index("static void request_send_firmware(")
    scheduler = source.index("static int shub_download_opcode(")
    next_function = source.index("static int shub_sipc_read(", scheduler)
    program = STUBS + source[declarations:end + 1] + source[helper:next_function] + MAIN
    exe = work / "schedule"
    # Donor assigns fw_head/fw_body but never uses them.
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                    "-Wno-unused-but-set-variable", "-x", "c", "-", "-o", exe],
                   input=program, text=True, check=True, cwd=work)
    return subprocess.check_output([exe], text=True, cwd=work).splitlines()


def test(original, patched):
    # f = file open, o = opcode, s = accepted, w = 200 ms request.
    outcomes = ("ffos", "f", "ffo", "ffo" + "wo" * 9 + "s", "ffo" + "wo" * 9, "ffoffos")
    cases = len(outcomes) * 3**7
    if len(original) != cases or len(patched) != cases:
        raise ValueError("incomplete driver output")
    for index, (before, after) in enumerate(zip(original, patched)):
        scenario, mask = divmod(index, 3**7)
        configured = [mask // 3**i % 3 == 2 for i in range(7)]
        events = [name + (outcomes[scenario] if present else "")
                  for name, present in zip("ABCDEFG", configured)]
        old = "".join(event + "w" for event in events)
        new = "".join(event + ("w" if present else "")
                      for event, present in zip(events, configured))
        trace, sep, calibration = before.partition("=")
        if trace != old or not sep or not calibration or after != new + "=" + calibration:
            raise ValueError(f"mismatch at scenario {scenario}, mask {mask}: {before!r} -> {after!r}")
    print(f"PASS {cases} donor schedule comparisons, synthetic kernel I/O")
    print("accelerometer alone, no retries: requested waits 1400 -> 200 ms")


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: python3 test_slots.py /path/to/shub_core.c")
    data = Path(sys.argv[1]).read_bytes()
    if hashlib.sha256(data).hexdigest() != ORIGINAL_SHA256:
        raise SystemExit("expected unmodified pinned donor shub_core.c")
    with tempfile.TemporaryDirectory(dir=HERE.parents[2] / "_") as directory:
        work = Path(directory)
        driver = work / DRIVER
        driver.parent.mkdir(parents=True)
        driver.write_bytes(data)
        subprocess.run(["patch", "--batch", "--fuzz=0", "-p1", "-i",
                        HERE / "skip-empty-slots.patch"], cwd=work, check=True)
        test(run(data.decode(), work), run(driver.read_text(), work))


if __name__ == "__main__":
    main()
