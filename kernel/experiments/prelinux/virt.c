/* QEMU virt only. PL011 and fw_cfg are separate from the replayed sensor.
 * See QEMU hw/arm/virt.c, hw/display/ramfb.c and docs/specs/fw_cfg.rst. */
#include <stdint.h>
#include "platform.h"

#define REG(type, addr) (*(volatile type *)(uintptr_t)(addr))
enum { UART = 0x09000000, CFG = 0x09020000 };

static void say(const char *s)
{
    do {
        while (REG(uint32_t, UART + 0x18) & 32) { }
        REG(uint32_t, UART) = *s ? *s : '\n';
    } while (*s++);
}

void fatal(void)
{
    say("ERROR");
    for (;;)
        __asm__ volatile("wfi");
}

void checkpoint(const char *phase, const unsigned *pixels)
{
    (void)pixels;
    say(phase);
    /* Hold this frame for independent display capture. The replay clock
     * stands still while the test controller inspects the display. */
    while (REG(uint32_t, UART + 0x18) & 16) { }
    if ((REG(uint32_t, UART) & 0xff) != 'n')
        fatal();
}

static unsigned read_cfg(unsigned bytes)
{
    unsigned result = 0;
    while (bytes--)
        result = (result << 8) | REG(uint8_t, CFG);
    return result;
}

static unsigned ramfb_key(void)
{
    static const char name[] = "etc/ramfb";
    REG(uint16_t, CFG + 8) = __builtin_bswap16(0x19); /* FW_CFG_FILE_DIR */
    unsigned count = read_cfg(4);
    if (count > 4096)
        return 0;
    for (unsigned i = 0; i < count; ++i) {
        unsigned size = read_cfg(4), key = read_cfg(2);
        read_cfg(2);
        int match = size == 28;
        for (unsigned j = 0; j < 56; ++j) {
            unsigned byte = read_cfg(1);
            if (j < sizeof(name) && byte != (unsigned)name[j])
                match = 0;
        }
        if (match)
            return key;
    }
    return 0;
}

/* Little-endian CPU, big-endian DMA descriptor and RAMFB configuration.
 * Both addresses fit the low 32 bits of the respective 64-bit field. */
int publish(unsigned *pixels)
{
    static unsigned key;
    if (!key)
        key = ramfb_key();
    if (!key)
        return 0;
    uint32_t mode[7] = {0, (uintptr_t)pixels, 0x34325258, 0, 720, 1280, 720 * 4};
    for (unsigned i = 0; i < 7; ++i)
        mode[i] = __builtin_bswap32(mode[i]);
    volatile uint32_t dma[4] = {
        __builtin_bswap32((key << 16) | 0x18), /* SELECT | WRITE */
        __builtin_bswap32(sizeof(mode)), 0, __builtin_bswap32((uintptr_t)mode)
    };
    __asm__ volatile("dsb sy" ::: "memory");
    REG(uint32_t, CFG + 16) = 0;
    REG(uint32_t, CFG + 20) = __builtin_bswap32((uintptr_t)dma);
    __asm__ volatile("dsb sy" ::: "memory");
    /* QEMU completes this transfer before returning from the MMIO write. */
    return dma[0] == 0;
}
