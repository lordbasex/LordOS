/* logind.h — a standalone session's card and input through systemd-logind (see logind.c, docs/SESSIONS.md,
 * "Without lord-sessiond: logind"). */
#ifndef LORD_HW_LOGIND_H
#define LORD_HW_LOGIND_H

typedef struct {
    /* the session is on the screen: fds[0] is the card (logind made it DRM master), the rest keyboards and mice;
     * the callee owns them all (main.c display_attach) */
    void (*attach)(const int *fds, int n);
    /* logind is taking the devices away (another console): leave the card and the input now (display_detach) */
    void (*detach)(void);
    /* more keyboards or mice while on the screen; the callee owns the fds */
    void (*add_inputs)(const int *fds, int n);
    /* logind refused the session's devices: the session can't show anything and ends */
    void (*failed)(const char *why);
} LogindHost;

/* card: the DRM node to show on (/dev/dri/cardN). Asks logind, on the system bus (hw/sysbus.c, which must be up),
 * for this process's session, takes control of it and takes the card and every /dev/input/event*; attach comes once
 * they are given. -1 if it can't even ask (no system bus). */
int  logind_start(const char *card, const LogindHost *host);
int  logind_active(void);               /* logind_start asked, and nothing failed */
/* Ctrl+Alt+Fn: logind switches to that console (Seat.SwitchTo), pausing our devices first */
void logind_switch_to(int vt);

#endif
