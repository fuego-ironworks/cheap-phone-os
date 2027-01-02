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
long os_openat(int directory, const char *name, int flags);
int os_watch_input(void);
int os_regular(int fd);
int os_mount_files(void);
int os_boot_options(char *buffer, unsigned capacity);
/* On hide ('-'), x selects the pixel retention policy in frame.h.
 * DISPLAY_READY only wakes the command loop. It does not change focus. */
enum { DISPLAY_READY = '!' };
struct command { unsigned short op, x, y; uint32_t generation; };
struct poll_slot { int fd; short events, revents; };
void os_poll(struct poll_slot *slots, unsigned count, int timeout);
struct frame;
long os_frame_pages(struct frame *frame);
struct child { long pid; int pipe, requests, replies; struct frame *frame; };
void os_release(struct child *child);
int os_ack(int fd, int status);
int os_flip(uint32_t generation, uint64_t timestamp, uint32_t operation);
uint32_t os_generation(void);
long os_pid(void);
long os_start(const char *path, struct child *child);
long os_reap(void);
int os_send(int fd, struct command message);
int os_receive(struct command *message);
void os_wait(int fd, int timeout_ms);
void mark(const char *event, uint64_t ns);
#endif
