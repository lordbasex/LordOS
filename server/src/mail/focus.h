/* focus.h — Mail's Focused / Other split and a message's importance, the fixed rules (docs/MAIL.md "Focused and
 * Other"). Pure functions (no I/O, no locks), shared by lord-maild and tests/mail_test.c. Stage 4 of the Mail roadmap
 * puts Lumo's judgement on top; these rules stay as the fallback with the model off.
 *
 * A message goes to Other when its headers say a program sent it to many people (List-Unsubscribe, List-Id,
 * Precedence: bulk/list/junk, Auto-Submitted other than "no") and its sender is not someone the person knows: an
 * address in Contacts, someone they wrote to (the recipients of their Sent folders) or someone whose mail they
 * answered. Everything else is Focused. */
#ifndef LORD_MAIL_FOCUS_H
#define LORD_MAIL_FOCUS_H

#include <stddef.h>
#include <stdint.h>

enum { FOCUS_BULK = 1, FOCUS_PRIO_HIGH = 2, FOCUS_PRIO_LOW = 4,
       FOCUS_NOAUTO = 8 };   /* (stage 6) Return-Path <> or X-Auto-Response-Suppress all/oof/autoreply: no automatic reply */

/* The hints in a message's header block (only the fields named above, plus X-Priority, Importance and Priority):
 * FOCUS_BULK, and FOCUS_PRIO_HIGH or FOCUS_PRIO_LOW (X-Priority 1–2 / 4–5, Importance high / low, Priority urgent /
 * non-urgent). Header names match without case; a field folded over several lines counts. */
uint32_t focus_header_hints(const char *hdr, size_t hlen);

/* A set of addresses (folded to lower case ASCII; at most FOCUS_SET_MAX, more are dropped). */
#define FOCUS_SET_MAX 20000
typedef struct { char **slot; size_t cap, n; } FocusSet;
void focus_set_init(FocusSet *s);
void focus_set_free(FocusSet *s);
void focus_set_add(FocusSet *s, const char *email);             /* "" or an address without @ is ignored */
int  focus_set_has(const FocusSet *s, const char *email);
/* Every address of an address list as lord-maild keeps it ("Ana <ana@x.org>, <bo@y.com>, cy@z.net"). */
void focus_set_add_list(FocusSet *s, const char *list);

/* Focused (1) or Other (0): bulk mail from a sender not in `known` is Other. */
int focus_is_focused(uint32_t hints, const char *from_email, const FocusSet *known);
/* (Mail roadmap stage 4) The same, after what the person taught it: a sender in `no` (they moved its mail to Other) is
 * Other, one in `yes` (moved to Focused) is Focused, whatever the headers say; `no` wins. Either set may be NULL. */
int focus_decide(uint32_t hints, const char *from_email, const FocusSet *known, const FocusSet *yes, const FocusSet *no);

#endif
