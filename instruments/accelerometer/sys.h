#ifndef INSTRUMENT_SYS_H
#define INSTRUMENT_SYS_H
#include <stdint.h>
long os_open(const char *path, int flags);
long os_entries(int fd, void *ptr, unsigned size);
long os_read(int fd, void *ptr, unsigned size);
long os_ioctl(int fd, unsigned long request, void *arg);
void *os_map(int fd, unsigned size, unsigned long long offset);
void os_close(int fd);
void os_unmap(void *ptr, unsigned size);
int mount_devices(void);
uint64_t now_ns(void);
struct command { unsigned short op, x, y; };
long os_pid(void);
long os_start(const char *path, int *sender);
long os_reap(void);
int os_send(int fd, struct command message);
int os_receive(struct command *message);
void os_wait(int fd, int timeout_ms);
void mark(const char *event, uint64_t ns);
#endif
