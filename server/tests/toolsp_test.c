/* toolsp_test.c — Mail stage 7's arrival rules in C (src/mail/toolsp.c) decide like apps/mail/toolsmodel.js
 * (server/tests/mail_tools_model_test.mjs): receipts, blocked, screened, VIP, known senders. */
#include "../src/mail/toolsp.h"
#include <stdio.h>

static int fails, checks;
#define CHECK(c, what) do { checks++; if (!(c)) { fails++; fprintf(stderr, "FAIL %s\n", what); } } while (0)

int main(void) {
    CHECK(tools_is_receipt("Tu factura de noviembre", NULL), "factura");
    CHECK(tools_is_receipt("Your receipt from Example", NULL), "receipt");
    CHECK(tools_is_receipt("x", "billing@shop.com"), "a billing sender");
    CHECK(tools_is_receipt("x", "invoices+eu@shop.com"), "invoices+");
    CHECK(tools_is_receipt("ORDER CONFIRMATION #123", NULL), "order confirm*");
    CHECK(tools_is_receipt("Seu pedido foi enviado", NULL), "seu pedido");
    CHECK(tools_is_receipt("Votre re\xc3\xa7u", NULL), "reçu");
    CHECK(!tools_is_receipt("Meeting tomorrow", "ana@x.y"), "not a receipt");
    CHECK(!tools_is_receipt("Receipts are boring", NULL), "a whole word only (receipts)");
    CHECK(!tools_is_receipt("prefacturado", NULL), "a whole word only (inside another)");
    CHECK(!tools_is_receipt("x", "billingdept@x.y"), "a billing sender needs a separator");
    CHECK(!tools_is_receipt(NULL, NULL), "nothing");

    ToolsRules r = { 0 };
    focus_set_init(&r.approved); focus_set_init(&r.blocked); focus_set_init(&r.vip);
    r.screener = 1; r.receipts = 1;
    focus_set_add(&r.approved, "known@x.y");
    focus_set_add(&r.blocked, "spam@x.y");
    focus_set_add(&r.vip, "boss@x.y");
    CHECK(tools_arrival(&r, "spam@x.y", "hi") == TA_BLOCK, "blocked");
    CHECK(tools_arrival(&r, "SPAM@X.Y", "hi") == TA_BLOCK, "blocked, any case");
    CHECK(tools_arrival(&r, "new@x.y", "hi") == TA_SCREEN, "screened");
    CHECK(tools_arrival(&r, "boss@x.y", "Invoice 42") == TA_NONE, "VIP passes");
    CHECK(tools_arrival(&r, "known@x.y", "Invoice 42") == TA_RECEIPT, "receipt from a known sender");
    CHECK(tools_arrival(&r, "known@x.y", "hi") == TA_NONE, "known sender");
    CHECK(tools_arrival(&r, "", "Invoice") == TA_NONE, "no address");
    CHECK(tools_arrival(&r, NULL, "Invoice") == TA_NONE, "NULL address");
    r.screener = 0;
    CHECK(tools_arrival(&r, "new@x.y", "Invoice 42") == TA_RECEIPT, "screener off: receipts still sorted");
    r.receipts = 0;
    CHECK(tools_arrival(&r, "new@x.y", "Invoice 42") == TA_NONE, "both off");
    CHECK(tools_arrival(&r, "spam@x.y", "x") == TA_BLOCK, "blocked even with both off");
    /* the arrival mark (QA ws226, 12.6): the first mail after the rules are turned on is sorted, old mail never */
    {
        ToolsRules off = { 0 };
        focus_set_init(&off.approved); focus_set_init(&off.blocked); focus_set_init(&off.vip);
        CHECK(!tools_rules_on(&off), "no rule on");
        focus_set_add(&off.blocked, "spam@x.y");
        CHECK(tools_rules_on(&off), "a blocked sender alone is a rule");
        focus_set_free(&off.approved); focus_set_free(&off.blocked); focus_set_free(&off.vip);
        ToolsMark m = { 0, 0 };
        uint32_t from = 99;
        int ch = 0;
        tools_mark_start(&m, 1700, 22);                      /* the screener turned on over an Inbox whose top is 22 */
        CHECK(m.validity == 1700 && m.uid == 22, "turned on: the mark at the Inbox's top");
        CHECK(tools_mark_sync(&m, 1700, 22, &from, &ch) == 0 && !ch, "a sync with nothing new sorts nothing");
        CHECK(tools_mark_sync(&m, 1700, 24, &from, &ch) == 1 && from == 22 && ch && m.uid == 24, "the first mail after turning on is sorted (23, 24)");
        CHECK(tools_mark_sync(&m, 1700, 24, &from, &ch) == 0 && !ch, "and only once");
        CHECK(tools_mark_sync(&m, 1700, 25, &from, &ch) == 1 && from == 24, "the next one too");
        CHECK(tools_mark_sync(&m, 1700, 20, &from, &ch) == 0 && m.uid == 25, "mail deleted: the mark never goes back");
        CHECK(tools_mark_sync(&m, 1801, 300, &from, &ch) == 0 && ch && m.validity == 1801 && m.uid == 300, "the Inbox rebuilt: from now on, nothing old sorted");
        ToolsMark e = { 0, 0 };
        tools_mark_start(&e, 1700, 0);                       /* an empty Inbox */
        CHECK(e.validity == 1700 && e.uid == 0, "an empty Inbox has a mark at 0");
        CHECK(tools_mark_sync(&e, 1700, 1, &from, &ch) == 1 && from == 0, "its first mail ever is sorted");
        ToolsMark n = { 0, 0 };
        tools_mark_start(&n, 0, 0);                          /* an account added later: its Inbox was never synced */
        CHECK(n.validity == 0, "an Inbox never synced gets no mark");
        CHECK(tools_mark_sync(&n, 1900, 5000, &from, &ch) == 0 && ch && n.uid == 5000, "its first sync sorts none of its old mail");
        CHECK(tools_mark_sync(&n, 1900, 5001, &from, &ch) == 1 && from == 5000, "and what comes after is sorted");
        ToolsMark r2 = { 1700, 24 };                         /* a mark read from the saved file after a restart */
        CHECK(tools_mark_sync(&r2, 1700, 26, &from, &ch) == 1 && from == 24, "after a restart: what came while lord-maild was down is sorted");
        ToolsMark z = { 0, 0 };
        CHECK(tools_mark_sync(&z, 0, 7, &from, &ch) == 0 && !ch, "no uidvalidity yet: nothing");
    }
    focus_set_free(&r.approved); focus_set_free(&r.blocked); focus_set_free(&r.vip);
    printf("toolsp-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
