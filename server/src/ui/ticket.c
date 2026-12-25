/* ticket.c — see ticket.h */
#include "ticket.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const struct { const char *name; int kind, how, person; } kinds[] = {
    { "media", TK_MEDIA, FSO_PART, 0 }, { "doc", TK_DOC, FSO_NEW, 0 }, { "vault", TK_VAULT, FSO_PRIVATE, 1 },
    { "mail", TK_MAIL, FSO_OVER, 0 }, { "kit", TK_KIT, FSO_KIT, 1 }, { "speech", TK_SPEECH, FSO_PART_OVER, 0 },
};
#define KINDS (sizeof kinds / sizeof kinds[0])

static struct { FsaMade *m; int kind, number; } cur;
static int last;

int ticket_kind(const char *name, int *how) {
    for (size_t i = 0; name && i < KINDS; i++) if (!strcmp(name, kinds[i].name)) { *how = kinds[i].how; return kinds[i].kind; }
    return TK_NONE;
}

int ticket_person_only(int kind) {
    for (size_t i = 0; i < KINDS; i++) if (kinds[i].kind == kind) return kinds[i].person;
    return 0;
}

int ticket_open(FsaMade *m, int kind) {
    last = last >= 0x3fffffff ? 1 : last + 1;
    cur.m = m;
    cur.kind = kind;
    return cur.number = last;
}

void ticket_close(void) { cur.m = NULL; cur.kind = TK_NONE; cur.number = 0; }

int ticket_take(JSContext *c, JSValueConst v, int kind, FsaMade *out) {
    int32_t n = 0;
    if (!cur.m || !JS_IsNumber(v) || JS_ToInt32(c, &n, v) || n != cur.number || kind != cur.kind) return -1;
    *out = *cur.m;
    *cur.m = (FsaMade){ .fd = -1, .dirfd = -1 };
    ticket_close();
    return 0;
}

int ticket_take_fd(JSContext *c, JSValueConst v, int kind) {
    FsaMade m;
    if (ticket_take(c, v, kind, &m)) return -1;
    if (m.dirfd >= 0) close(m.dirfd);
    free(m.real);
    free(m.tmp);
    return m.fd;
}
