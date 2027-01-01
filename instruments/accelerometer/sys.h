#ifndef INSTRUMENT_SYS_H
#define INSTRUMENT_SYS_H
#include <stdint.h>
long os_open(const char *path, int flags);
long os_read(int fd, void *ptr, unsigned size);
long os_ioctl(int fd, unsigned long request, void *arg);
void *os_map(int fd, unsigned size, unsigned long long offset);
void os_close(int fd);
void os_unmap(void *ptr, unsigned size);
int mount_devices(void);
uint64_t now_ns(void);
void sleep_ms(unsigned ms);
void mark(const char *event, uint64_t ns);
#endif
