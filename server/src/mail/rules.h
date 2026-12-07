/* rules.h — Mail's rules (Mail roadmap stage 6, docs/MAIL.md "Rules"): the pure part, shared by lord-maild (rulesd.c)
 * and tests/mail_test.c. No I/O, no locks.
 *
 * The rules live in Mail's accounts file ("rules": [ … ], display data, no secret), written by the person in Settings →
 * Rules or by Alma's "create rule" card (apps/mail/rulesmodel.js; the person saves it). A rule:
 *
 *   { "id":"r1", "name":"…", "on":true, "acct":"" (every account) | "<id>",
 *     "when":["new","manual"], "match":"all"|"any",
 *     "if":[ { "field":"from"|"to"|"subject"|"body"|"any"|"att"|"list", "op":"contains"|"is"|"domain"|"not", "value":"…" } ],
 *     "unless":[ … the same … ],
 *     "do":{ "move":"<folder>" | absent, "trash":true, "junk":true, "read":true, "flag":true, "label":1..38, "stop":true } }
 *
 * Only Inbox mail is looked at. Matching folds ASCII case only; "body" is the start of the text lord-maild keeps (the
 * preview). Actions are only what the person could do with the mouse: move, Trash (never delete forever), Junk, mark
 * read, flag, label. Nothing is sent, forwarded or opened. */
#ifndef LORD_MAIL_RULES_H
#define LORD_MAIL_RULES_H

#include <stddef.h>
#include <stdint.h>
#include "../sec/json.h"

#define RULES_MAX 100
#define RULE_CONDS_MAX 8
#define RULE_VALUE_MAX 160

enum { RF_FROM = 1, RF_TO, RF_SUBJECT, RF_BODY, RF_ANY, RF_ATT, RF_LIST };
enum { RO_CONTAINS = 1, RO_IS, RO_DOMAIN, RO_NOT };
enum { RW_NEW = 1, RW_MANUAL = 2 };
enum { RA_MOVE = 1, RA_TRASH = 2, RA_JUNK = 4, RA_READ = 8, RA_FLAG = 16, RA_LABEL = 32 };

typedef struct { int field, op; char value[RULE_VALUE_MAX]; } RuleCond;
typedef struct {
    char id[24];
    char acct[40];                  /* "" every account */
    int on, when, all;              /* all: every condition (1) or any (0) */
    RuleCond c[RULE_CONDS_MAX]; int nc;
    RuleCond x[RULE_CONDS_MAX]; int nx;   /* exceptions: any one that matches skips the rule */
    int act, label, stop;
    char folder[512];
} Rule;

/* What a rule looks at (the strings lord-maild keeps; NULL is ""). */
typedef struct {
    const char *from_name, *from_email, *to, *cc, *subject, *preview;
    int att, bulk;
} RuleMsg;

/* The rules of the accounts file's "rules" array: valid ones only (an unknown field, operator or action, an empty value
 * where one is needed, a rule with no condition or no action is dropped), at most max. */
int rules_parse(const JVal *arr, Rule *out, int max);
/* One rule from a JSON object (0 ok, -1 invalid). */
int rule_parse(const JVal *o, Rule *r);
int rule_match(const Rule *r, const RuleMsg *m);

/* What the rules (in order) do to one message, at most once each, however many rules match: read, flag, the labels
 * (labels.h label_bit(k) for label k), and one place (the first rule that sends it somewhere: RA_MOVE with its folder, RA_TRASH or
 * RA_JUNK; 0 none). Returns how many rules matched. */
#include "labels.h"
typedef struct { int read, flag; uint64_t labels; int place; const char *folder; } RuleDecision;
int rules_decide(const Rule *rs, int n, const RuleMsg *m, RuleDecision *d);

#endif
