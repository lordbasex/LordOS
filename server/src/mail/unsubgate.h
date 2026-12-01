/* unsubgate.h — lord-server's grant for one-click unsubscribe (docs/MAIL.md "Unsubscribe"; approved by the maintainer on
 * 2026-11-30). Mail's own request {"op":"unsubscribe","mode":"post","host":"…",…} — the person pressed Unsubscribe —
 * lets lord-maild connect once, within 60 s, to that host on port 443, and lord-server's connector then refuses every
 * address that isn't public (mailc.c). An AI agent's input (Hands) gives no grant and the request is refused. lord-maild
 * POSTs only if the message's own List-Unsubscribe names that same host (unsubd.c). Linked into lord-server and the
 * broker's tests. */
#ifndef LORD_MAIL_UNSUBGATE_H
#define LORD_MAIL_UNSUBGATE_H

#include <stddef.h>

/* Mail's request: 0 pass (and a grant when it is an unsubscribe POST); 1 refuse it (*code "hands" or "bad"). */
int unsub_gate(const char *json, size_t len, int agent_input, const char **code);
/* uses the grant for host:port, if there is one (1) */
int unsub_take_grant(const char *host, int port);

#endif
