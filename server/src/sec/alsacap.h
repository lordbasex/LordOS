/* alsacap.h — who has a sound card open to record, from the kernel (/proc/asound), without PipeWire: for the capture
 * indicator only (sec/pwguard.c), as hw/camuse.h is for the cameras. Read only, no device is opened: an inotify watch on
 * the capture nodes of /dev/snd says when to look, and nothing is read while no card is in use. */
#ifndef LORD_SEC_ALSACAP_H
#define LORD_SEC_ALSACAP_H

#define ALSACAP_MAX 128
typedef struct { int pid, running; } AlsaCap;           /* the process that opened it; is it recording now */

int    alsacap_start(void);                             /* 0 ok */
int    alsacap_fd(void);                                /* the inotify fd, -1 none */
void   alsacap_dispatch(void);
int    alsacap_tick(double now_ms);                     /* 1: what alsacap_now says changed */
double alsacap_timeout(double now_ms);                  /* ms to the next look, -1 none */
int    alsacap_now(AlsaCap *out, int max);              /* this user's processes only */

/* A substream's status file: 0 and who has it open, or -1 (closed, or not that file). pid: a thread's. */
int    alsacap_parse(const char *text, AlsaCap *out);
/* Every open capture substream under root (/proc/asound). */
int    alsacap_scan(const char *root, AlsaCap *out, int max);

#endif
