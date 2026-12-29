/* bkclisrv.h — lord-server's end of the lordos-backup command's session channel (bkcli.h, bkclisrv.c). Everything
 * runs on the main thread, from the main loop's poll(), as lord.backup's calls do. */
#ifndef LORD_BACKUP_BKCLISRV_H
#define LORD_BACKUP_BKCLISRV_H

#include <poll.h>

#define BKCLISRV_PEERS 4
#define BKCLISRV_FDS   (1 + BKCLISRV_PEERS)

/* listens on $XDG_RUNTIME_DIR/lordos-backup.sock; only in a session's lord-server whose backups are running
 * (backup_start). 0, or -1 (no channel: the command then says there is no session) */
int  bkclisrv_start(void);
/* who may be asking, for `open`: 0 the person here, 1 nobody at this screen for sure (it is locked, or a remote desktop's viewer or the screen-sharing API is
 * connected), 2 an AI agent has the input (main.c).
 * Until it is set nobody opens anything */
void bkclisrv_set_who(int (*who)(void));
/* its descriptors for poll() (at most BKCLISRV_FDS); how many */
int  bkclisrv_pollfds(struct pollfd *p, int max);
/* after poll(): p and n as bkclisrv_pollfds gave them */
void bkclisrv_dispatch(const struct pollfd *p, int n);
/* ms until a peer's time is up (it is then closed by bkclisrv_dispatch), or -1 */
int  bkclisrv_timeout_ms(void);

#endif
