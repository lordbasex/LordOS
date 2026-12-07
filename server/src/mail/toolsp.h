/* toolsp.h — Mail stage 7's arrival rules in C (docs/MAIL.md "Beyond the classic client"): the same decisions as
 * apps/mail/toolsmodel.js arrivalAction and isReceipt, so lord-maild applies the screener, blocked senders and the receipts
 * box while Mail is closed (toolsd.c). Pure; tests/toolsp_test.c checks the cases mail_tools_model_test.mjs checks. */
#ifndef LORD_TOOLSP_H
#define LORD_TOOLSP_H

#include "focus.h"

#include <stdint.h>

enum { TA_NONE = 0, TA_BLOCK, TA_SCREEN, TA_RECEIPT };

typedef struct {
    int screener, receipts;
    FocusSet approved, blocked, vip;   /* addresses, case-folded */
} ToolsRules;

/* an invoice or a receipt: the subject's words (es, en, pt, de, fr, it, pl, id) or a billing sender's address */
int tools_is_receipt(const char *subject, const char *email);
/* a new Inbox message: blocked → TA_BLOCK; VIP → none; the screener on and not approved → TA_SCREEN; receipts on and a
 * receipt → TA_RECEIPT */
int tools_arrival(const ToolsRules *r, const char *email, const char *subject);

/* The arrival mark of an account's Inbox: the mail above it is new and is sorted once, the mail at or under it never is.
 * validity 0: no mark yet. A mark may sit at uid 0 (the rules turned on over an empty Inbox). */
typedef struct { uint32_t validity, uid; } ToolsMark;
/* any arrival rule on: the screener, the receipts box or a blocked sender */
int tools_rules_on(const ToolsRules *r);
/* The rules were just turned on (off before): the mark goes to the Inbox's top as it is now (the highest uid the server
 * gave out: uidnext - 1, or the highest cached one), so the first mail that arrives after is sorted even while Mail is
 * closed, and nothing that was there before is. An Inbox never synced (validity 0) gets no mark: its first sync starts it. */
void tools_mark_start(ToolsMark *m, uint32_t validity, uint32_t top);
/* After an Inbox sync with the rules on: 1 when the uids above *from are to be sorted, 0 when nothing is (the first sync
 * of an Inbox without a mark, or an Inbox the server rebuilt: from now on). The mark moves to maxuid; *changed says if
 * it has to be saved. */
int tools_mark_sync(ToolsMark *m, uint32_t validity, uint32_t maxuid, uint32_t *from, int *changed);

#endif
