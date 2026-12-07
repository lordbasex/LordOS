/* toolsp.c — Mail stage 7's arrival rules (toolsp.h), the C twin of apps/mail/toolsmodel.js. */
#include "toolsp.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

static int wordch(unsigned char c) { return isalnum(c) || c == '_'; }

/* the subject's words, as RECEIPT_SUBJECT: whole words; an entry ending in '*' also takes more letters after it */
static const char *const SUBJECT[] = {
    "receipt", "invoice", "your order", "order confirm*", "payment received", "payment confirm*", "factura", "recibo",
    "comprobante", "boleta", "tu compra", "tu pedido", "su compra", "su pedido", "fatura", "nota fiscal", "seu pedido",
    "sua compra", "rechnung", "quittung", "facture", "re\xc3\xa7u", "ricevuta", "fattura", "faktura", "kwitansi", "struk",
};
/* the sender's address starts with one of these and then one of @ . + _ - (RECEIPT_SENDER) */
static const char *const SENDER[] = {
    "billing", "invoice", "invoices", "receipt", "receipts", "payment", "payments", "facturacion", "facturaci\xc3\xb3n",
    "faturamento", "factura", "facturas", "rechnung",
};

static int has_word(const char *s, const char *w) {
    size_t wl = strlen(w);
    int prefix = wl && w[wl - 1] == '*';
    if (prefix) wl--;
    size_t n = strlen(s);
    for (size_t i = 0; i + wl <= n; i++) {
        if (strncasecmp(s + i, w, wl)) continue;
        if (i && wordch((unsigned char)s[i - 1])) continue;
        size_t e = i + wl;
        if (prefix) while (e < n && wordch((unsigned char)s[e])) e++;
        if (e < n && wordch((unsigned char)s[e])) continue;
        return 1;
    }
    return 0;
}

int tools_is_receipt(const char *subject, const char *email) {
    for (size_t i = 0; subject && i < sizeof SUBJECT / sizeof SUBJECT[0]; i++) if (has_word(subject, SUBJECT[i])) return 1;
    for (size_t i = 0; email && i < sizeof SENDER / sizeof SENDER[0]; i++) {
        size_t l = strlen(SENDER[i]);
        if (!strncasecmp(email, SENDER[i], l) && email[l] && strchr("@.+_-", email[l])) return 1;
    }
    return 0;
}

int tools_arrival(const ToolsRules *r, const char *email, const char *subject) {
    if (!r || !email || !strchr(email, '@')) return TA_NONE;
    if (focus_set_has(&r->blocked, email)) return TA_BLOCK;
    if (focus_set_has(&r->vip, email)) return TA_NONE;
    if (r->screener && !focus_set_has(&r->approved, email)) return TA_SCREEN;
    if (r->receipts && tools_is_receipt(subject, email)) return TA_RECEIPT;
    return TA_NONE;
}

int tools_rules_on(const ToolsRules *r) { return r && (r->screener || r->receipts || r->blocked.n); }

void tools_mark_start(ToolsMark *m, uint32_t validity, uint32_t top) {
    if (!validity) { m->validity = 0; m->uid = 0; return; }
    m->validity = validity;
    m->uid = top;
}

int tools_mark_sync(ToolsMark *m, uint32_t validity, uint32_t maxuid, uint32_t *from, int *changed) {
    *changed = 0;
    *from = 0;
    if (!validity) return 0;
    if (!m->validity || m->validity != validity) {          /* no mark, or the Inbox was rebuilt: from now on */
        m->validity = validity;
        m->uid = maxuid;
        *changed = 1;
        return 0;
    }
    if (maxuid <= m->uid) return 0;
    *from = m->uid;
    m->uid = maxuid;
    *changed = 1;
    return 1;
}
