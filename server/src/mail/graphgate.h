/* graphgate.h — what an AI agent's input may not ask of Microsoft Graph (Mail roadmap stage 5): changing the mailbox's
 * automatic replies or its server rules changes what the mailbox does with every message that arrives, so those are
 * the person's own (like Mail's Settings, which marks them handsDeny). lord-server refuses them while an agent owns the
 * input (Hands), in sec/brokermail.c (the isolated Mail) and ui/js_mail.c (Mail in the session). Reading them is fine. */
#ifndef LORD_MAIL_GRAPHGATE_H
#define LORD_MAIL_GRAPHGATE_H

#include <string.h>

static inline int graph_op_person_only(const char *op) {
    return op && (!strcmp(op, "ms-autoreply-set") || !strcmp(op, "ms-rule-save") || !strcmp(op, "ms-rule-delete") || !strcmp(op, "ms-rule-enable"));
}

#endif
