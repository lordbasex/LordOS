/* autoreply.c — whether a new message gets an automatic reply (autoreply.h). */
#include "autoreply.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

int autoreply_robot(const char *email) {
    if (!email || !*email) return 1;
    const char *at = strchr(email, '@');
    if (!at || at == email) return 1;
    char lp[128];
    size_t n = (size_t)(at - email);
    if (n >= sizeof lp) n = sizeof lp - 1;
    size_t k = 0;
    for (size_t i = 0; i < n; i++) if (email[i] != '-' && email[i] != '_' && email[i] != '.') lp[k++] = (char)tolower((unsigned char)email[i]);
    lp[k] = 0;
    static const char *const exact[] = { "noreply", "donotreply", "mailerdaemon", "postmaster", "nobody", "noresponder", "noresponse", "naoresponda" };
    for (size_t i = 0; i < sizeof exact / sizeof exact[0]; i++) if (!strcmp(lp, exact[i])) return 1;
    static const char *const prefix[] = { "noreply", "donotreply", "bounce", "mailerdaemon", "postmaster" };
    for (size_t i = 0; i < sizeof prefix / sizeof prefix[0]; i++) if (!strncmp(lp, prefix[i], strlen(prefix[i]))) return 1;
    /* list software: name-request, name-owner, owner-name */
    if (strcasestr(email, "-request@") || strcasestr(email, "-owner@") || !strncasecmp(email, "owner-", 6)) return 1;
    return 0;
}

/* the address appears in an address list as lord-maild keeps it */
static int names(const char *list, const char *addr) {
    if (!list || !addr || !*addr) return 0;
    size_t n = strlen(addr);
    for (const char *p = list; (p = strcasestr(p, addr)); p += n) {
        char before = p == list ? ' ' : p[-1], after = p[n];
        int lb = before == ' ' || before == '<' || before == ',' || before == '"';
        int la = after == 0 || after == '>' || after == ',' || after == ' ' || after == '"';
        if (lb && la) return 1;
    }
    return 0;
}

int autoreply_should(const AutoReplyCfg *c, const AutoReplyMsg *m, const char *own, int64_t now, int64_t last) {
    if (!c || !m || !c->on) return 0;
    if (c->from && now < c->from) return 0;
    if (c->until && now > c->until) return 0;
    if (m->bulk || m->noauto || m->junk) return 0;
    if (c->known_only && !m->known) return 0;
    if (!m->from_email || !strchr(m->from_email, '@') || strpbrk(m->from_email, " \r\n<>,;\"")) return 0;
    if (autoreply_robot(m->from_email)) return 0;
    if (own && *own && !strcasecmp(own, m->from_email)) return 0;
    /* only mail that names the person: not a list's or a Bcc's */
    if (!names(m->to, own) && !names(m->cc, own)) return 0;
    /* only fresh mail: the person's backlog, or a message dated in the future, never */
    if (m->date < now - 2 * 86400 || m->date > now + 86400) return 0;
    /* and before the replies were turned on: a message that arrived earlier doesn't get one */
    if (c->from && m->date < c->from - 3600) return 0;
    int days = c->days >= 1 && c->days <= 30 ? c->days : 4;
    if (last && now - last < (int64_t)days * 86400) return 0;
    return 1;
}
