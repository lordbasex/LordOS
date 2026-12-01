/* toolsp.h — Mail stage 7's arrival rules in C (docs/MAIL.md "Beyond the classic client"): the same decisions as
 * apps/mail/toolsmodel.js arrivalAction and isReceipt, so lord-maild applies the screener, blocked senders and the receipts
 * box while Mail is closed (toolsd.c). Pure; tests/toolsp_test.c checks the cases mail_tools_model_test.mjs checks. */
#ifndef LORD_TOOLSP_H
#define LORD_TOOLSP_H

#include "focus.h"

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

#endif
