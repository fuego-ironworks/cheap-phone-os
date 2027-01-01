#ifndef PRELINUX_PLATFORM_H
#define PRELINUX_PLATFORM_H

/* Acknowledgement means a published buffer, never proof of visible light. */
int publish(unsigned *pixels);
void checkpoint(const char *phase, const unsigned *pixels);
void fatal(void) __attribute__((noreturn));

#endif
