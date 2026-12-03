/* secuse.c — see secuse.h. */
#include "secuse.h"

#include <stdio.h>
#include <string.h>

typedef struct { char *out; size_t cap, n; int bad; } Out;

static void put(Out *o, const char *s, size_t n) {
    if (o->bad || n > o->cap - o->n) { o->bad = 1; return; }
    memcpy(o->out + o->n, s, n);
    o->n += n;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }
/* one line of a request: nothing in it may end the line or the argument */
static void line(Out *o, const char *s, size_t n) {
    if (memchr(s, '\n', n) || memchr(s, '\r', n) || memchr(s, 0, n)) { o->bad = 1; return; }
    put(o, s, n);
}
static int done(const Out *o) { return o->bad ? -1 : (int)o->n; }

int secuse_user_passwd(char *out, size_t cap, const char *name, const char *pass, size_t pass_n, const char *cur, size_t cur_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !name || !name[0] || !pass || !pass_n || (!cur && cur_n)) return -1;
    line(&o, name, strlen(name));
    put(&o, "\n", 1);
    line(&o, pass, pass_n);
    put(&o, "\n", 1);
    if (cur_n) line(&o, cur, cur_n);
    return done(&o);
}

int secuse_user_add(char *out, size_t cap, const char *name, const char *full, const char *pass, size_t pass_n, int admin) {
    Out o = { out, cap, 0, 0 };
    if (!out || !name || !name[0] || !full || !pass || !pass_n) return -1;
    line(&o, name, strlen(name));
    put(&o, "\n", 1);
    line(&o, full, strlen(full));
    put(&o, "\n", 1);
    line(&o, pass, pass_n);
    put(&o, admin ? "\n1" : "\n0", 2);
    return done(&o);
}

int secuse_keyring_unlock(char *out, size_t cap, const char *pass, size_t pass_n) {
    Out o = { out, cap, 0, 0 };
    if (!out || !pass || !pass_n) return -1;
    puts_(&o, "{\"op\":\"unlock\",\"v\":\"login\",\"method\":\"session\",\"password\":\"");
    for (size_t i = 0; i < pass_n; i++) {
        unsigned char ch = (unsigned char)pass[i];
        if (ch == '"' || ch == '\\') { char e[2] = { '\\', (char)ch }; put(&o, e, 2); }
        else if (ch < 0x20 || ch == 0x7f) { char e[8]; snprintf(e, sizeof e, "\\u%04x", ch); put(&o, e, 6); }
        else put(&o, (const char *)&ch, 1);
    }
    puts_(&o, "\"}");
    return done(&o);
}
