/* ticket.h — a file made or opened on a worker (fsasync.c), on its way to the native that hands it to a helper.
 *
 * lord.fs.createAsync(path, kind) answers { ok, file } and lord.fs.readAsync(path, 'file') too: file is a number that stands for the
 * open file, in place of its path, in the call for that kind and only while the answer is being delivered. What isn't taken then is
 * closed, and deleted if it was made for this (fsasync_dispatch). JavaScript never has the descriptor. */
#ifndef LORD_TICKET_H
#define LORD_TICKET_H

#include "../fsasync.h"
#include "quickjs.h"

enum { TK_NONE, TK_MEDIA, TK_DOC, TK_VAULT, TK_MAIL, TK_KIT, TK_SPEECH, TK_INPUT };

int  ticket_kind(const char *name, int *how);      /* "media"… → TK_*, and how it is made (fsasync.h FSO_*); TK_NONE: no such kind */
int  ticket_person_only(int kind);                 /* its native refuses an AI agent's input: so does making the file */
int  ticket_open(FsaMade *m, int kind);            /* → its number, good until ticket_close */
void ticket_close(void);
/* the file v stands for, now the caller's (fsasync_drop puts it away). 0, or -1: not a ticket, of another kind, or taken */
int  ticket_take(JSContext *c, JSValueConst v, int kind, FsaMade *out);
/* the same for a caller that only writes to it: its descriptor, or -1 */
int  ticket_take_fd(JSContext *c, JSValueConst v, int kind);

#endif
