/* labels.h — Mail's labels as message flags (pure; build/mail-test). A label is a slot, 1..MAIL_LABELS: what it is
 * called and its color are Mail's own (labels.json, apps/mail/labelsmodel.js). Slots 1..6 are the six colors older
 * versions had, the keywords $label1..$label6 other mail programs use too; 7..38 are $label7..$label38. On a server
 * that keeps keywords (PERMANENTFLAGS \*) they sync like any flag; on one that doesn't (Outlook.com) they are kept on
 * this computer only, with the pin (imap.c). */
#ifndef LORD_MAIL_LABELS_H
#define LORD_MAIL_LABELS_H
#include <stdint.h>
#include <string.h>

#define MAIL_LABELS 38
#define F_LABEL_BASE ((uint64_t)256)             /* F_LABEL1 */
#define F_LABELS ((((uint64_t)63) << 8) | 0xFFFFFFFF00000000ull)

/* slot k → its bit (0 for a slot that doesn't exist) */
static inline uint64_t label_bit(int k) {
    if (k >= 1 && k <= 6) return F_LABEL_BASE << (k - 1);
    if (k >= 7 && k <= MAIL_LABELS) return (uint64_t)1 << (32 + k - 7);
    return 0;
}

/* "label1".."label38" (a request's flag name) or "$label1".."$label38" (the keyword, any case of "label") → its slot,
 * else 0: digits only, no sign, no leading zero, nothing after */
static inline int label_slot(const char *s, size_t n) {
    if (n && s[0] == '$') { s++; n--; }
    if (n < 6 || n > 7) return 0;
    static const char L[] = "label";
    for (int i = 0; i < 5; i++) if ((s[i] | 32) != L[i]) return 0;
    if (s[5] < '1' || s[5] > '9') return 0;
    int k = s[5] - '0';
    if (n == 7) { if (s[6] < '0' || s[6] > '9') return 0; k = k * 10 + (s[6] - '0'); }
    return k >= 1 && k <= MAIL_LABELS ? k : 0;
}
#endif
