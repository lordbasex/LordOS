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
    focus_set_free(&r.approved); focus_set_free(&r.blocked); focus_set_free(&r.vip);
    printf("toolsp-test: %d/%d checks passed\n", checks - fails, checks);
    return fails ? 1 : 0;
}
